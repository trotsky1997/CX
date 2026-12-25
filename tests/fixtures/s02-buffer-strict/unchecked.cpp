// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
std::byte unguarded(cx::Result<std::reference_wrapper<const std::byte>> item) {
    return (*item).get();
}
