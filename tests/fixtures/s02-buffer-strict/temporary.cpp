// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
cx::Bytes dangling() {
    return cx::Buffer::with_size(1).bytes();
}
