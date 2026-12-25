// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
cx::Result<std::reference_wrapper<int>> escaped() {
    cx::StaticVec<int, 2> local;
    if (!local.try_push(42)) return cx::Unexpected(cx::Error(cx::ErrorCode::out_of_range));
    return local.try_at(0);
}
