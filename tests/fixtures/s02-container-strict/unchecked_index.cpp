// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
// Compile-only: an expected reference may contain the bounds error instead.
int bad(cx::StaticVec<int,2>& values,int index) {
    return values.try_at(index)->get();
}
