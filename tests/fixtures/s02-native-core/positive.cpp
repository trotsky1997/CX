// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
int main() {
    cx::StaticVec<int, 2> values;
    if (!values.try_push(42)) return 1;
    const auto item=values.try_at(0);
    if (!item) return 2;
    return item->get()==42 ? 0 : 3;
}
