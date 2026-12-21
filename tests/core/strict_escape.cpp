// SPDX-License-Identifier: Apache-2.0
// Both variants must diagnose CX2004, even with Core on an -isystem path.
// There is no dereference or out-of-range operation in the caller.
#include <cx/core/bounded.hpp>

auto escape([[maybe_unused]] cx::Bounded<int, 0, 1> index) {
    int owner[2]{};
    std::span<const int, 2> view(owner);
#ifdef CX_ESCAPE_AT
    return cx::core::at(view, index);
#else
    return cx::core::slice(view, 0, 1);
#endif
}
