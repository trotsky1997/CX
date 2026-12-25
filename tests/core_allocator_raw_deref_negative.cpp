// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
// Negative fixture: a standard allocator's resource pointer is not a license
// for arbitrary explicit raw-pointer dereference in Strict user code.
std::pmr::memory_resource& forbidden(cx::Buffer& owned){
    return *owned.get_allocator().resource();
}
