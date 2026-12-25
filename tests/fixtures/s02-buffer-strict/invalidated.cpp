// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
int stale() {
    auto owner=cx::Buffer::with_size(3);
    const auto bytes=owner.bytes();
    owner.clear();
    return std::to_integer<int>(bytes[0]);
}
