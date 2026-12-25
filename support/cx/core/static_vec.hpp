#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded.hpp"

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

enum class StaticVecError : std::uint8_t {
    full,
    out_of_range,
    empty,
};

[[nodiscard]] constexpr std::string_view error_code(StaticVecError err) noexcept {
    switch (err) {
    case StaticVecError::full:
        return "cx.core.full";
    case StaticVecError::empty:
        return "cx.core.empty";
    case StaticVecError::out_of_range:
        return "cx.core.out_of_range";
    }
    return "cx.core.unknown";
}

// Fixed-capacity inline-storage vector backed by std::array<std::optional<T>, N>.
// Allocates no container storage and never manages raw uninitialized memory
// manually (it is NOT a contiguous span<T> or layout-optimized vector; T itself
// may still allocate). Requires non-throwing destruction of T.
//
// Copy and move follow normal std::array<std::optional<T>, N> semantics; a
// moved-from StaticVec is NOT guaranteed to be empty.
//
// Borrow/lifetime invalidation: references returned by try_at() borrow the
// specific std::optional<T> slot and are invalidated when that slot is popped,
// cleared, moved from, overwritten by assignment, or when the StaticVec is
// destroyed.
template <class T, std::size_t N>
    requires(std::same_as<T, std::remove_cv_t<T>> && !std::is_reference_v<T> &&
             std::is_object_v<T> && std::is_nothrow_destructible_v<T>)
class StaticVec {
    std::array<std::optional<T>, N> slots_{};
    std::size_t size_{0};

  public:
    using value_type = T;
    static constexpr std::size_t max_capacity = N;

    constexpr StaticVec() noexcept = default;
    ~StaticVec() noexcept = default;

    StaticVec(const StaticVec &)
        requires std::copy_constructible<T>
    = default;

    // Self-safe explicit reconstruction: clears old target first, then emplaces
    // each active source slot and increments size_ only after construction
    // succeeds. On exception, preserves the basic guarantee (old target is
    // discarded; target retains only the valid constructed prefix with zero
    // engaged slots beyond size_).
    StaticVec &operator=(const StaticVec &other) noexcept(std::is_nothrow_copy_constructible_v<T>)
        requires std::copy_constructible<T>
    {
        if (this == &other)
            return *this;
        clear();
        if constexpr (N > 0) {
            for (std::size_t i = 0; i < other.size_; ++i) {
                const auto &src = other.slots_[i];
                if (!src.has_value())
                    break;
                slots_[size_].emplace(*src);
                ++size_;
            }
        }
        return *this;
    }

    StaticVec(StaticVec &&) noexcept(std::is_nothrow_move_constructible_v<T>)
        requires std::move_constructible<T>
    = default;

    // Self-safe explicit move reconstruction: clears old target first, then
    // move-constructs each active source slot and increments size_ only after
    // emplace succeeds. On exception, target retains only the valid constructed
    // prefix with zero engaged slots beyond size_. Moved-from source slots
    // remain present with normal moved-from T semantics.
    StaticVec &operator=(StaticVec &&other) noexcept(std::is_nothrow_move_constructible_v<T>)
        requires std::move_constructible<T>
    {
        if (this == &other)
            return *this;
        clear();
        if constexpr (N > 0) {
            for (std::size_t i = 0; i < other.size_; ++i) {
                auto &src = other.slots_[i];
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

    // Construct directly in the next inline slot, including elements that
    // cannot be copied or moved. Full rejection never invokes T's constructor.
    template <class... Args>
        requires std::constructible_from<T, Args &&...>
    [[nodiscard]] Result<void, StaticVecError>
    try_emplace(Args &&...args) noexcept(std::is_nothrow_constructible_v<T, Args &&...>) {
        if constexpr (N == 0) {
            return std::unexpected(StaticVecError::full);
        } else {
            if (size_ >= N)
                return std::unexpected(StaticVecError::full);
            slots_[size_].emplace(std::forward<Args>(args)...);
            ++size_;
            return {};
        }
    }

    // Checks capacity before forwarding/moving value so full rejection leaves
    // the caller's source untouched. A throwing constructor does not grow size.
    template <class U = T>
        requires std::constructible_from<T, U &&>
    [[nodiscard]] Result<void, StaticVecError>
    try_push(U &&value) noexcept(std::is_nothrow_constructible_v<T, U &&>) {
        return try_emplace(std::forward<U>(value));
    }

    // Destroys only the last active element, including non-movable T.
    // Earlier slots and references are unchanged; the removed slot's lifetime ends.
    [[nodiscard]] Result<void, StaticVecError> discard_back() noexcept {
        if (size_ == 0)
            return std::unexpected(StaticVecError::empty);
        --size_;
        slots_[size_].reset();
        return {};
    }

    // Removes and returns the last element. Constrained to nothrow
    // move-constructible T so popping and returning cannot lose an element to
    // an exception.
    [[nodiscard]] std::optional<T> try_pop() noexcept
        requires std::is_nothrow_move_constructible_v<T>
    {
        if constexpr (N == 0) {
            return std::nullopt;
        } else {
            if (size_ == 0)
                return std::nullopt;
            const std::size_t idx = size_ - std::size_t{1};
            auto &slot = slots_[idx];
            if (!slot.has_value()) {
                size_ = idx;
                return std::nullopt;
            }
            std::optional<T> out(std::in_place, std::move(*slot));
            slot.reset();
            size_ = idx;
            return out;
        }
    }

    // Destroys active elements in reverse order and resets size_ to 0.
    void clear() noexcept {
        if constexpr (N > 0) {
            while (size_ > 0) {
                --size_;
                slots_[size_].reset();
            }
        }
    }

    // Checked lvalue-only access accepts integers and Bounded indices, checks the
    // live extent before narrowing. Rvalue and const-rvalue borrows are
    // deleted to prevent dangling references to temporary containers.
    template <class... Explicit, detail::index_value Index>
        requires(sizeof...(Explicit) == 0)
    [[nodiscard]] Result<std::reference_wrapper<T>, StaticVecError>
    try_at(Index index) & noexcept {
        if constexpr (N == 0) {
            (void)index;
            return std::unexpected(StaticVecError::out_of_range);
        } else {
            if (!detail::index_in_range(index, size_))
                return std::unexpected(StaticVecError::out_of_range);
            auto &slot = slots_[static_cast<std::size_t>(detail::unwrap_index(index))];
            if (!slot.has_value())
                return std::unexpected(StaticVecError::out_of_range);
            return std::ref(*slot);
        }
    }

    template <class... Explicit, detail::index_value Index>
        requires(sizeof...(Explicit) == 0)
    [[nodiscard]] Result<std::reference_wrapper<const T>, StaticVecError>
    try_at(Index index) const & noexcept {
        if constexpr (N == 0) {
            (void)index;
            return std::unexpected(StaticVecError::out_of_range);
        } else {
            if (!detail::index_in_range(index, size_))
                return std::unexpected(StaticVecError::out_of_range);
            const auto &slot = slots_[static_cast<std::size_t>(detail::unwrap_index(index))];
            if (!slot.has_value())
                return std::unexpected(StaticVecError::out_of_range);
            return std::cref(*slot);
        }
    }

    template <detail::index_value Index> void try_at(Index) && = delete;
    template <detail::index_value Index> void try_at(Index) const && = delete;
};

} // namespace cx
