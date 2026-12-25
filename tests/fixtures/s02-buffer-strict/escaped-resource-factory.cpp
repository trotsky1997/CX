// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
// Compile-only. The factory cannot lengthen the caller's resource lifetime.
cx::Buffer dangling() {
    std::pmr::monotonic_buffer_resource local;
    return cx::Buffer::with_size(2,local);
}
