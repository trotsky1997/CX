// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_pe_debug.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {

struct PeImportedModule {
    std::string dll;
    bool delayed = false;
};

struct PeImportInfo {
    cx::debug::PeArchitecture architecture = cx::debug::PeArchitecture::unknown;
    std::vector<PeImportedModule> modules;
};

struct PeImportParseResult {
    std::optional<PeImportInfo> info;
    std::string error;
    explicit operator bool() const noexcept { return info.has_value(); }
};

// Inventory DLL names from ordinary and delay import descriptors in a local
// PE file image. Absent directories produce no entries. Names and descriptor
// order are preserved, including duplicates. No DLLs are loaded or resolved.
PeImportParseResult parse_pe_imports(std::string_view bytes);

} // namespace cx::msvc
