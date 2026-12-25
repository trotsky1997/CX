// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
cx::Result<cx::Bytes> dangling() {
    const auto owner=cx::Buffer::with_size(2);
    return owner.slice(0,1);
}
