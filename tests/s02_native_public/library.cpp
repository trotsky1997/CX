// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
#include <cx/core/ring.hpp>

// Source uses only the installed public headers. No copied STL/container stubs.
int observe(const cx::StaticVec<int, 2>& values, const cx::Ring<int, 2>& queue) {
    const auto a = values.try_at(1);
    if (!a) return -1;
    const auto b = queue.try_at(0);
    if (!b) return -2;
    return a->get() + b->get();
}
