// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <optional>
#include <string_view>
#include <vector>

namespace cx::fmt {
struct IncludeSortResult {
    std::vector<Edit> edits;
};

// Plans edits only. Callers must explicitly apply the returned edits.
// When range is supplied, only complete include groups inside it are considered.
IncludeSortResult plan_include_sort(std::string_view source,
                                    std::optional<ByteRange> range = std::nullopt);
} // namespace cx::fmt
