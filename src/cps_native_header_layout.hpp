// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_filesets.hpp"
#include "cps_native_file_delivery.hpp"

#include <map>

namespace cx::cps {

// Installed public headers grouped by their owning component. Logical paths
// use CPS prefix notation and resolved paths refer to the installation prefix.
struct NativeHeaderLayout {
    string package;
    std::map<string, std::vector<FileSetEntry>> components;
};

// Project the header copies in a native delivery plan into CPS file entries.
// The plan is the source of ownership and destination information. No files
// are inspected or written. Conflicting destinations return an error.
Result<NativeHeaderLayout> native_header_layout(const NativeFileSetPlan& plan);

} // namespace cx::cps
