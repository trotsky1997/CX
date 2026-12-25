#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"
#include <utility>
#include <vector>

namespace cx {

// Owns arbitrary bytes using the standard allocator. Allocation failures follow
// the standard container. Copies of the owner are explicit through clone().
class Buffer {
    std::vector<std::byte> storage_;

  public:
    Buffer() noexcept = default;
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;
    Buffer(Buffer &&other) noexcept : storage_(std::move(other.storage_)) {
        other.storage_ = std::vector<std::byte>{};
    }
    Buffer &operator=(Buffer &&other) noexcept {
        if (this != &other) {
            storage_ = std::move(other.storage_);
            other.storage_ = std::vector<std::byte>{};
        }
        return *this;
    }

    [[nodiscard]] static Buffer copy(Bytes input) {
        Buffer result;
        if (!input.empty())
            result.storage_.assign(input.begin(), input.end());
        return result;
    }
    [[nodiscard]] static Buffer with_size(std::size_t size) {
        Buffer result;
        result.storage_.resize(size);
        return result;
    }
    [[nodiscard]] Buffer clone() const { return copy(bytes()); }

    // An independent owner of an exact range, including arbitrary byte values.
    // A zero-length range at size() is valid; invalid ranges never allocate.
    [[nodiscard]] Result<Buffer> copy_slice(std::size_t offset, std::size_t count) const {
        if (offset > storage_.size() || count > storage_.size() - offset)
            return std::unexpected(Error::out_of_range(CoreOperation::slice));
        return copy(bytes().subspan(offset, count));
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
