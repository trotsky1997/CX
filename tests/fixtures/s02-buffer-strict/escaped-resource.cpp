// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
// Compile-only. The returned owner would still use an already destroyed PMR resource.
cx::Buffer dangling() {
    std::pmr::monotonic_buffer_resource local;
    return cx::Buffer(local);
}
