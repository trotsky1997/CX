// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
// Compile-only language constraint: deleted rvalue owner borrowing entry point.
void bad() { (void)cx::StaticVec<int,1>{}.try_at(0); }
