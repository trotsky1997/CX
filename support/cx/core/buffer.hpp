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
// the moved-from object is valid for destruction or reassignment, with no
// promise of an empty state and no post-consume access in Strict.
// copies remain explicit and own their independent storage. Allocation failures
// follow the standard container. No implicit fallback to another resource.
class Buffer {
    std::pmr::vector<std::byte> storage_;

  public:
    using allocator_type = std::pmr::polymorphic_allocator<std::byte>;
    Buffer() noexcept : storage_(std::pmr::new_delete_resource()) {}
    explicit Buffer(allocator_type allocator) noexcept : storage_(allocator) {}
    explicit Buffer(std::pmr::memory_resource& resource) noexcept : storage_(&resource) {}
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;
    Buffer(Buffer &&) noexcept = default;
    Buffer &operator=(Buffer &&other) noexcept {
        if (this != &other) {
            // A polymorphic allocator does not propagate on vector move
            // assignment. Rebuild the member through its noexcept move
            // constructor instead, so unequal resources never copy/allocate.
            std::destroy_at(&storage_);
            std::construct_at(&storage_, std::move(other.storage_));
        }
        return *this;
    }

    [[nodiscard]] static Buffer copy(
        Bytes input, allocator_type allocator = allocator_type(std::pmr::new_delete_resource())) {
        Buffer result(allocator);
        if (!input.empty())
            result.storage_.assign(input.begin(), input.end());
        return result;
    }
    [[nodiscard]] static Buffer copy(Bytes input, std::pmr::memory_resource& resource) {
        return copy(input, allocator_type(&resource));
    }
    [[nodiscard]] static Buffer with_size(
        std::size_t size, allocator_type allocator = allocator_type(std::pmr::new_delete_resource())) {
        Buffer result(allocator);
        result.storage_.resize(size);
        return result;
    }
    [[nodiscard]] static Buffer with_size(std::size_t size, std::pmr::memory_resource& resource) {
        return with_size(size, allocator_type(&resource));
    }
    [[nodiscard]] Buffer clone() const { return copy(bytes(), get_allocator()); }
    [[nodiscard]] Buffer clone(allocator_type target) const { return copy(bytes(), target); }
    [[nodiscard]] Buffer clone(std::pmr::memory_resource& target) const { return clone(allocator_type(&target)); }
    // The allocator is a value describing a borrowed resource, not a loan
    // of its internal storage. It does not extend that resource's lifetime.
    [[nodiscard]] allocator_type get_allocator() const & noexcept { return storage_.get_allocator(); }
    allocator_type get_allocator() const && = delete;
    [[nodiscard]] bool uses_resource(std::pmr::memory_resource& resource) const noexcept {
        return get_allocator().resource() == &resource;
    }

    // A checked element reference or slice borrows current storage. Any
    // physical reallocation, clear, destruction or move invalidates the
    // owner's borrow contract; shrinking invalidates erased elements.
    template<class... Explicit, detail::index_value Index>
        requires(sizeof...(Explicit)==0)
    [[nodiscard]] Result<std::reference_wrapper<std::byte>> try_at(Index index) & noexcept {
        return cx::try_at(storage_,index);
    }
    template<class... Explicit, detail::index_value Index>
        requires(sizeof...(Explicit)==0)
    [[nodiscard]] Result<std::reference_wrapper<const std::byte>> try_at(Index index) const & noexcept {
        return cx::try_at(storage_,index);
    }
    template<detail::index_value Index> void try_at(Index) && = delete;
    template<detail::index_value Index> void try_at(Index) const && = delete;

    template<class... Explicit, detail::index_value Offset, detail::index_value Count>
        requires(sizeof...(Explicit)==0)
    [[nodiscard]] Result<MutableBytes> slice(Offset offset, Count count) & noexcept {
        return cx::slice(storage_,offset,count);
    }
    template<class... Explicit, detail::index_value Offset, detail::index_value Count>
        requires(sizeof...(Explicit)==0)
    [[nodiscard]] Result<Bytes> slice(Offset offset, Count count) const & noexcept {
        return cx::slice(storage_,offset,count);
    }
    template<detail::index_value Offset, detail::index_value Count> void slice(Offset, Count) && = delete;
    template<detail::index_value Offset, detail::index_value Count> void slice(Offset, Count) const && = delete;

    // An independent owner of an exact range. Validate signed/unsigned or
    // bounded arguments before narrowing; invalid ranges never allocate.
    template<class... Explicit, detail::index_value Offset, detail::index_value Count>
        requires(sizeof...(Explicit)==0)
    [[nodiscard]] Result<Buffer> copy_slice(Offset offset, Count count) const {
        auto selected = slice(offset,count);
        if (!selected) return cx::Unexpected(selected.error());
        return copy(*selected,get_allocator());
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
