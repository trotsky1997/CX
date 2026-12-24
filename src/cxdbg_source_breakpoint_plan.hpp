// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_line_table.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug {

// Selects source locations from an already-owned line table. Paths are matched
// after converting separators to '/' and removing redundant '.' components.
// Matching remains case-sensitive and does not access files or debug data.
struct SourceBreakpointPlan {
    std::string source_path;
    std::uint32_t requested_line = 0;
    std::uint32_t selected_line = 0;
    bool exact = false;
    bool ambiguous = false;
    std::vector<Location> locations;
};

// In exact mode, only records on requested_line are eligible. Otherwise the
// closest recorded line at or after requested_line is selected. All addresses
// on the selected line are returned; ambiguous is true when there is more than
// one such address. An empty result means the source or eligible line is absent.
SourceBreakpointPlan plan_source_breakpoint(
    const LineTable& table, std::string_view source_path,
    std::uint32_t requested_line, bool exact = false,
    std::string_view module = {});

} // namespace cx::debug
