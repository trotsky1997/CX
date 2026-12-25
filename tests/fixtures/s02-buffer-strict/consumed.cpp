// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
// Compile-only; after moving a noncopyable owner the Strict source is consumed.
std::size_t bad() {
    auto owner = cx::Buffer::with_size(2);
    auto destination = std::move(owner);
    return owner.size();
}
