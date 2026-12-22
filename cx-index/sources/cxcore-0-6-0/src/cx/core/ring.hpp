#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "result.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx {

enum class RingError : std::uint8_t {
    full,
    empty,
};

[[nodiscard]] constexpr std::string_view error_code(RingError err) noexcept {
    switch (err) {
    case RingError::full:
        return "cx.core.full";
    case RingError::empty:
        return "cx.core.empty";
    }
    return "cx.core.unknown";
}

// Fixed-capacity single-threaded FIFO ring buffer backed by inline
// std::array<std::optional<T>, N> plus head and size cursors.
// Allocates no container storage and manages no raw memory manually (not a
// contiguous span<T> and not concurrent/atomic; T itself may still allocate).
// Requires non-throwing destruction of T. N == 0 is supported without modulo 0.
//
// Assignment exception guarantee (basic guarantee, no strong rollback):
// Copy/move assignment clears the old target first and reconstructs active
// source elements in FIFO order, incrementing size_ only after each emplace
// succeeds. On exception, the old target is discarded and the target retains
// only the valid constructed FIFO prefix with zero engaged slots outside size_.
// Moved-from source slots remain active with T's normal moved-from state.
template <class T, std::size_t N>
    requires(std::same_as<T, std::remove_cv_t<T>> && !std::is_reference_v<T> &&
             std::is_object_v<T> && std::is_nothrow_destructible_v<T>)
class Ring {
    std::array<std::optional<T>, N> slots_{};
    std::size_t head_{0};
    std::size_t size_{0};

    // Computes (head_ + offset) % N without addition overflow or modulo.
    // Precondition: N > 0, head_ < N, offset < N.
    [[nodiscard]] constexpr std::size_t slot_index(std::size_t offset) const noexcept {
        const std::size_t tail_space = N - head_;
        return offset < tail_space ? (head_ + offset) : (offset - tail_space);
    }

    constexpr void advance_head() noexcept {
        head_ = (head_ + std::size_t{1} == N) ? std::size_t{0} : (head_ + std::size_t{1});
    }

  public:
    using value_type = T;
    static constexpr std::size_t max_capacity = N;

    constexpr Ring() noexcept = default;
    ~Ring() noexcept = default;

    Ring(const Ring &)
        requires std::copy_constructible<T>
    = default;

    Ring &operator=(const Ring &other) noexcept(std::is_nothrow_copy_constructible_v<T>)
        requires std::copy_constructible<T>
    {
        if (this == &other)
            return *this;
        clear();
        if constexpr (N > 0) {
            for (std::size_t i = 0; i < other.size_; ++i) {
                const auto &src = other.slots_[other.slot_index(i)];
                if (!src.has_value())
                    break;
                slots_[size_].emplace(*src);
                ++size_;
            }
        }
        return *this;
    }

    Ring(Ring &&) noexcept(std::is_nothrow_move_constructible_v<T>)
        requires std::move_constructible<T>
    = default;

    Ring &operator=(Ring &&other) noexcept(std::is_nothrow_move_constructible_v<T>)
        requires std::move_constructible<T>
    {
        if (this == &other)
            return *this;
        clear();
        if constexpr (N > 0) {
            for (std::size_t i = 0; i < other.size_; ++i) {
                auto &src = other.slots_[other.slot_index(i)];
                if (!src.has_value())
                    break;
                slots_[size_].emplace(std::move(*src));
                ++size_;
            }
        }
        return *this;
    }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return N; }

    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }

    // Checks capacity before forwarding/moving value so full rejection leaves
    // the caller's source untouched. Commits size_ only after emplace succeeds.
    template <class U = T>
        requires std::constructible_from<T, U &&>
    [[nodiscard]] Result<void, RingError>
    try_push(U &&value) noexcept(std::is_nothrow_constructible_v<T, U &&>) {
        if constexpr (N == 0) {
            (void)value;
            return std::unexpected(RingError::full);
        } else {
            if (size_ >= N)
                return std::unexpected(RingError::full);
            const std::size_t dst = slot_index(size_);
            slots_[dst].emplace(std::forward<U>(value));
            ++size_;
            return {};
        }
    }

    // Removes and returns the oldest (front) element in FIFO order.
    // Constrained to nothrow move-constructible T so popping cannot lose an
    // element to an exception.
    [[nodiscard]] std::optional<T> try_pop() noexcept
        requires std::is_nothrow_move_constructible_v<T>
    {
        if constexpr (N == 0) {
            return std::nullopt;
        } else {
            if (size_ == 0)
                return std::nullopt;
            auto &slot = slots_[head_];
            if (!slot.has_value()) {
                advance_head();
                --size_;
                if (size_ == 0)
                    head_ = 0;
                return std::nullopt;
            }
            std::optional<T> out(std::in_place, std::move(*slot));
            slot.reset();
            advance_head();
            --size_;
            if (size_ == 0)
                head_ = 0;
            return out;
        }
    }

    // Destroys active elements in FIFO order and resets head_ and size_ to 0.
    void clear() noexcept {
        if constexpr (N > 0) {
            while (size_ > 0) {
                slots_[head_].reset();
                advance_head();
                --size_;
            }
            head_ = 0;
        }
    }

    // Checked lvalue-only borrow of the front element. Rvalue and const-rvalue
    // borrows are deleted to prevent dangling references to temporary rings.
    [[nodiscard]] Result<std::reference_wrapper<T>, RingError> try_front() & noexcept {
        if constexpr (N == 0) {
            return std::unexpected(RingError::empty);
        } else {
            if (size_ == 0)
                return std::unexpected(RingError::empty);
            auto &slot = slots_[head_];
            if (!slot.has_value())
                return std::unexpected(RingError::empty);
            return std::ref(*slot);
        }
    }

    [[nodiscard]] Result<std::reference_wrapper<const T>, RingError> try_front() const & noexcept {
        if constexpr (N == 0) {
            return std::unexpected(RingError::empty);
        } else {
            if (size_ == 0)
                return std::unexpected(RingError::empty);
            const auto &slot = slots_[head_];
            if (!slot.has_value())
                return std::unexpected(RingError::empty);
            return std::cref(*slot);
        }
    }

    void try_front() && = delete;
    void try_front() const && = delete;
};

} // namespace cx
