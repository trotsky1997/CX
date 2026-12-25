#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"
#include <memory>
#include <memory_resource>
#include <utility>
#include <vector>

namespace cx {

// Owns arbitrary bytes. An explicitly selected allocator resource is borrowed:
// it must outlive all buffers using it. Moves transfer the resource and storage;
// copies remain explicit and own their independent storage. Allocation failures
// follow the standard container. No implicit fallback to another resource.
class Buffer {
    std::pmr::vector<std::byte> storage_;

  public:
    Buffer() noexcept : Buffer(*std::pmr::new_delete_resource()) {}
    explicit Buffer(std::pmr::memory_resource& resource) noexcept : storage_(&resource) {}
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;
    Buffer(Buffer &&other) noexcept : storage_(std::move(other.storage_)) {
        other.storage_.clear();
    }
    Buffer &operator=(Buffer &&other) noexcept {
        if (this != &other) {
            // A polymorphic allocator does not propagate on vector move
            // assignment. Rebuild the member through its noexcept move
            // constructor instead, so unequal resources never copy/allocate.
            std::destroy_at(&storage_);
            std::construct_at(&storage_, std::move(other.storage_));
            other.storage_.clear();
        }
        return *this;
    }

    [[nodiscard]] static Buffer copy(Bytes input,
                                     std::pmr::memory_resource& resource = *std::pmr::new_delete_resource()) {
        Buffer result(resource);
        if (!input.empty())
            result.storage_.assign(input.begin(), input.end());
        return result;
    }
    [[nodiscard]] static Buffer with_size(std::size_t size,
                                          std::pmr::memory_resource& resource = *std::pmr::new_delete_resource()) {
        Buffer result(resource);
        result.storage_.resize(size);
        return result;
    }
    [[nodiscard]] Buffer clone() const { return copy(bytes(), resource()); }
    [[nodiscard]] Buffer clone(std::pmr::memory_resource& target) const { return copy(bytes(), target); }
    [[nodiscard]] std::pmr::memory_resource& resource() const & noexcept {
        return *storage_.get_allocator().resource();
    }
    std::pmr::memory_resource& resource() const && = delete;

    // An independent owner of an exact range, including arbitrary byte values.
    // A zero-length range at size() is valid; invalid ranges never allocate.
    [[nodiscard]] Result<Buffer> copy_slice(std::size_t offset, std::size_t count) const {
        if (offset > storage_.size() || count > storage_.size() - offset)
            return std::unexpected(Error::out_of_range(CoreOperation::slice));
        return copy(bytes().subspan(offset, count), resource());
    }

    [[nodiscard]] MutableBytes bytes() & noexcept { return storage_; }
    [[nodiscard]] Bytes bytes() const & noexcept { return storage_; }
    MutableBytes bytes() && = delete;
    Bytes bytes() const && = delete;
    [[nodiscard]] std::size_t size() const noexcept { return storage_.size(); }
    [[nodiscard]] std::size_t capacity() const noexcept { return storage_.capacity(); }
    [[nodiscard]] bool empty() const noexcept { return storage_.empty(); }
    void reserve(std::size_t capacity) { storage_.reserve(capacity); }
    void resize(std::size_t size) { storage_.resize(size); }
    void clear() noexcept { storage_.clear(); }
};

} // namespace cx
