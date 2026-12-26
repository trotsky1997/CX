#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "resource.hpp"
#include "scalar_buffer_storage.hpp"

namespace cx {

template<unsigned Capacity>
struct BoundedBufferBlock {
    static_assert(Capacity > 0 && Capacity <= 4096);
    int values[Capacity];
};

template<>
struct BoundedBufferBlock<4> {
    ScalarBufferStorage values;
};

// Owns a fixed maximum number of scalar int values, with one lazily acquired
// contiguous block. Resource must outlive the buffer even after move-from.
// Its acquire() returns a fresh exclusive Block (or null/throws); release()
// destroys precisely that Block and must not throw, as for ResourceOwner.
// Only the initialized logical prefix is accessible. No public raw pointer,
// span, iterator, or reference to a cell is returned; reads copy out. The
// capacity never changes and clear() does not allocate or release storage.
template<unsigned Capacity, class Resource>
class BoundedBuffer {
    static_assert(Capacity > 0 && Capacity <= 4096);
    using Block = BoundedBufferBlock<Capacity>;
    using Owner = ResourceOwner<Block, Resource>;
    Owner storage_;
    unsigned size_ = 0;

    bool ensure_storage() {
        return !storage_.empty() || storage_.replace();
    }
public:
    explicit BoundedBuffer(Resource& resource) noexcept : storage_(resource) {}
    BoundedBuffer(Resource&&) = delete;
    BoundedBuffer(const BoundedBuffer&) = delete;
    BoundedBuffer& operator=(const BoundedBuffer&) = delete;
    BoundedBuffer(BoundedBuffer&& other) noexcept
        : storage_(static_cast<Owner&&>(other.storage_)), size_(other.size_) {
        other.size_ = 0;
    }
    BoundedBuffer& operator=(BoundedBuffer&& other) noexcept {
        if (this != &other) {
            storage_ = static_cast<Owner&&>(other.storage_);
            size_ = other.size_;
            other.size_ = 0;
        }
        return *this;
    }

    [[nodiscard]] unsigned size() const noexcept { return size_; }
    [[nodiscard]] static constexpr unsigned capacity() noexcept { return Capacity; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] Resource& resource() const & noexcept { return storage_.resource(); }
    Resource& resource() const && = delete;

    [[nodiscard]] bool append(int value) {
        if (size_ == Capacity || !ensure_storage()) return false;
        storage_.get()->values[size_] = value;
        ++size_;
        return true;
    }
    // A rejected capacity or failed/throwing acquisition leaves the logical
    // prefix and resource association unchanged. Shrinking makes old cells
    // inaccessible; every newly exposed cell is explicitly assigned fill.
    [[nodiscard]] bool resize(unsigned count, int fill = 0) {
        if (count > Capacity) return false;
        if (count > size_) {
            if (!ensure_storage()) return false;
            Block* block = storage_.get();
            for (unsigned i = size_; i < count; ++i) block->values[i] = fill;
        }
        size_ = count;
        return true;
    }
    [[nodiscard]] bool read(unsigned index, int& value) const noexcept {
        if (index >= size_) return false;
        value = storage_.get()->values[index];
        return true;
    }
    [[nodiscard]] bool write(unsigned index, int value) noexcept {
        if (index >= size_) return false;
        storage_.get()->values[index] = value;
        return true;
    }
    void clear() noexcept { size_ = 0; }
    void reset() noexcept { size_ = 0; storage_.reset(); }
};
} // namespace cx
