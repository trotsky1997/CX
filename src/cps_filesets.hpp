// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

#include <string_view>
#include <vector>

namespace cx::cps {

// One declared file, in descriptor order. `logical` retains the CPS spelling
// used by consumers; `resolved` is its local path under the expanded root.
struct FileSetEntry {
    string type; // "includes" or "embeds"
    string logical;
    Path resolved;
};

// Expands every component `file_sets` declaration in order. Unsupported types,
// malformed declarations, and unsafe file paths return an Error; no files are read.
Result<std::vector<FileSetEntry>> expand_file_sets(const Package&, const Json& component);

} // namespace cx::cps
