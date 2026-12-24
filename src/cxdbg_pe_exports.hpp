// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_pe_debug.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug {

struct PeExport {
    std::uint32_t ordinal = 0;
    std::uint32_t rva = 0;
    // A function may have several names, or no name at all.
    std::vector<std::string> names;
    // Present when the EAT entry points into the export directory.
    std::optional<std::string> forwarder;
};

struct PeExportInfo {
    PeArchitecture architecture = PeArchitecture::unknown;
    std::string module_name;
    std::uint32_t ordinal_base = 0;
    std::vector<PeExport> exports;
};

struct PeExportParseResult {
    std::optional<PeExportInfo> info;
    std::string error;
    explicit operator bool() const noexcept { return info.has_value(); }
};

// Limits apply to the declared table sizes, individual strings, and the total
// number of string bytes copied into the result, respectively.
struct PeExportLimits {
    std::size_t max_functions = 65536;
    std::size_t max_names = 65536;
    std::size_t max_string_bytes = 4096;
    std::size_t max_total_string_bytes = 16 * 1024 * 1024;
};

// Decode exports from a PE file image supplied by the caller. No files are
// opened, forwarders are not resolved, and no executable bytes are modified.
// An image without an export directory succeeds with an empty export list.
// Unused EAT slots are omitted. RVAs of ordinary exports are preserved even
// when they do not have file-backed bytes, as exports can refer to data.
PeExportParseResult parse_pe_exports(std::string_view artifact_bytes,
                                     const PeExportLimits& limits = {});

} // namespace cx::debug
