#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar_collection_storage.hpp"
#include "scalar_result.hpp"

namespace cx {

// Concrete owning scalar sequence. Logical capacity can be selected from
// zero through the fixed physical capacity while empty. No heap storage,
// dangling element views, or throwing element construction.
class ScalarStaticVec {
    ScalarCollectionStorage slots_{};
    int size_ = 0;
    int capacity_ = static_cast<int>(sizeof(ScalarCollectionStorage) / sizeof(int));

public:
    [[nodiscard]] static constexpr int maximum_capacity() noexcept {
        return static_cast<int>(sizeof(ScalarCollectionStorage) / sizeof(int));
    }
    [[nodiscard]] constexpr int size() const noexcept { return size_; }
    [[nodiscard]] constexpr int capacity() const noexcept { return capacity_; }
    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] constexpr bool full() const noexcept { return size_ == capacity_; }

    [[nodiscard]] constexpr bool try_set_capacity(int n) noexcept {
        if (size_ != 0 || n < 0 || n > maximum_capacity()) return false;
        capacity_ = n;
        return true;
    }

    [[nodiscard]] constexpr bool try_push(int value) noexcept {
        if (size_ == capacity_) return false;
        slots_[size_] = value;
        ++size_;
        return true;
    }

    [[nodiscard]] constexpr ScalarResult try_pop() noexcept {
        if (size_ == 0)
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        --size_;
        return ScalarResult(slots_[size_]);
    }

    [[nodiscard]] constexpr ScalarResult try_at(int index) const noexcept {
        if (index < 0 || index >= size_)
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        return ScalarResult(slots_[index]);
    }

    constexpr void clear() noexcept { size_ = 0; }
};

} // namespace cx
