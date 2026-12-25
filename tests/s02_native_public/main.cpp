// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
#include <cx/core/ring.hpp>
int observe(const cx::StaticVec<int,2>&, const cx::Ring<int,2>&);
int main() {
    cx::StaticVec<int,2> values;
    if (!values.try_emplace(1) || !values.try_emplace(31)) return 1;
    cx::Ring<int,2> queue;
    if (!queue.try_emplace(7) || !queue.try_emplace(11)) return 2;
    if (!queue.discard_front() || !queue.try_emplace(13)) return 3;
    if (queue.try_at(2) || values.try_at(-1)) return 4;
    return observe(values, queue) == 42 ? 0 : 5;
}
