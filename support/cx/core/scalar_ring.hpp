#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar_collection_storage.hpp"
#include "scalar_result.hpp"

namespace cx {

// Concrete owning bounded FIFO. The next write is derived from head/size;
// no shifting, heap growth or borrowed element handle. Logical capacity
// may be zero: push refuses before indexing and pop/access also reject.
class ScalarRing {
    ScalarCollectionStorage slots_{};
    int size_ = 0;
    int head_ = 0;
    int capacity_ = static_cast<int>(sizeof(ScalarCollectionStorage) / sizeof(int));

    [[nodiscard]] constexpr int physical(int index) const noexcept {
        const int offset = head_ + index; // both within bounded scalar storage
        return offset < capacity_ ? offset : offset - capacity_;
    }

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
        head_ = 0;
        return true;
    }

    [[nodiscard]] constexpr bool try_push(int value) noexcept {
        if (size_ == capacity_) return false;
        slots_[physical(size_)] = value;
        ++size_;
        return true;
    }

    [[nodiscard]] constexpr ScalarResult try_pop() noexcept {
        if (size_ == 0)
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        const int value = slots_[head_];
        --size_;
        if (size_ == 0) {
            head_ = 0;
        } else {
            ++head_;
            if (head_ == capacity_) head_ = 0;
        }
        return ScalarResult(value);
    }

    [[nodiscard]] constexpr ScalarResult try_at(int index) const noexcept {
        if (index < 0 || index >= size_)
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        return ScalarResult(slots_[physical(index)]);
    }

    constexpr void clear() noexcept { size_ = 0; head_ = 0; }
};

} // namespace cx
