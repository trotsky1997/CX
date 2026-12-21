#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded.hpp"
#include <array>
#include <memory>
#include <memory_resource>
#include <optional>
#include <utility>

namespace cx::core {
// Fixed storage, no fallback allocation. Returned buffers own their lifetime
// token but expose no unchecked raw pointer after reset. Single-thread only.
template<std::size_t N>
class Arena {
    struct Region {
        std::array<std::byte,N> bytes{};
        std::size_t used = 0;
    };
    std::pmr::memory_resource* resource_;
    std::shared_ptr<Region> region_;
public:
    explicit Arena(std::pmr::memory_resource& r = *std::pmr::get_default_resource())
        : resource_(&r), region_(std::allocate_shared<Region>(std::pmr::polymorphic_allocator<Region>(&r))) {}
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;
    class Buffer {
        friend class Arena;
        std::weak_ptr<Region> region_;
        std::size_t offset_, length_;
        Buffer(const std::shared_ptr<Region>& r, std::size_t pos, std::size_t n)
            : region_(r), offset_(pos), length_(n) {}
    public:
        [[nodiscard]] Result<std::byte> read(std::size_t i) const noexcept {
            auto r = region_.lock();
            if (!r) return std::unexpected<Error>(Error{Errc::expired});
            if (i >= length_) return std::unexpected<Error>(Error{Errc::range});
            return r->bytes[offset_ + i];
        }
        [[nodiscard]] Result<void> write(std::size_t i, std::byte b) noexcept {
            auto r = region_.lock();
            if (!r) return std::unexpected<Error>(Error{Errc::expired});
            if (i >= length_) return std::unexpected<Error>(Error{Errc::range});
            r->bytes[offset_ + i] = b;
            return {};
        }
    };
    [[nodiscard]] Result<Buffer> allocate(std::size_t n) noexcept {
        if (n > N - region_->used) return std::unexpected<Error>(Error{Errc::exhausted});
        auto pos = region_->used;
        region_->used += n;
        return Buffer(region_, pos, n);
    }
    void reset() {
        // Replace the generation before invalidating existing buffers.
        Arena next(*resource_);
        region_.swap(next.region_);
    }
};

template<class T, std::size_t N>
class StaticVector {
    std::array<std::optional<T>, N> slots_{};
    std::size_t size_ = 0;
public:
    StaticVector() = default;
    StaticVector(const StaticVector&) = default;
    StaticVector(StaticVector&&) = default;
    StaticVector& operator=(const StaticVector&) = delete;
    StaticVector& operator=(StaticVector&&) = delete;
    constexpr std::size_t size() const noexcept { return size_; }
    template<class... Args> [[nodiscard]] constexpr Result<void> emplace(Args&&... args) {
        if (size_ == N) return std::unexpected<Error>(Error{Errc::exhausted});
        slots_[size_].emplace(std::forward<Args>(args)...);
        ++size_;
        return {};
    }
    [[nodiscard]] constexpr Result<std::span<T,1>> get(std::size_t i) & noexcept {
        if (i >= size_) return std::unexpected<Error>(Error{Errc::range});
        return std::span<T,1>(std::addressof(*slots_[i]), 1);
    }
    constexpr void clear() noexcept { while (size_) slots_[--size_].reset(); }
};
} // namespace cx::core
