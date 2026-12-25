// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
// Compile-only: the return's successful reference wrapper borrows a local owner.
cx::Result<std::reference_wrapper<int>,cx::StaticVecError> bad() {
    cx::StaticVec<int,1> stack;
    if(!stack.try_emplace(42)) return cx::Unexpected(cx::StaticVecError::full);
    return stack.try_at(0);
}
