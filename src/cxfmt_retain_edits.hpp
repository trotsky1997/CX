// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <utility>

namespace cx::fmt::detail {
// This private formatter operation owns a concrete Edit vector. The
// read-only removal predicate runs once per Edit in original order.
// Move only a distinct retained element into the next hole, then erase
// the discarded tail. No borrowed cursor is accepted or returned, no
// allocation, self-move, reorder, or implicit view conversion.
template<class Remove>
void erase_matching_edits(std::vector<Edit>& edits, const Remove& remove) {
    const auto size = edits.size();
    std::size_t write = 0;
    for (std::size_t read = 0; read < size; ++read) {
        if (remove(static_cast<const Edit&>(edits[read]))) continue;
        if (write != read) edits[write] = std::move(edits[read]);
        ++write;
    }
    if (write != size) edits.erase(edits.begin() + write, edits.end());
}
} // namespace cx::fmt::detail
