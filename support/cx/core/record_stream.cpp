// SPDX-License-Identifier: Apache-2.0
#include "record_stream.hpp"

namespace cx::io::detail {

std::size_t record_prefix_fallback(Bytes delimiter, std::size_t matched) noexcept {
    if (matched == 0)
        return 0;
    // Find a proper border of the matched prefix. This needs no auxiliary
    // allocation and preserves overlapping delimiter candidates.
    for (std::size_t keep = matched - 1; keep != 0; --keep) {
        bool equal = true;
        for (std::size_t i = 0; i < keep; ++i) {
            if (delimiter[i] != delimiter[matched - keep + i]) {
                equal = false;
                break;
            }
        }
        if (equal)
            return keep;
    }
    return 0;
}

} // namespace cx::io::detail
