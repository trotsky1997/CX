// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"
#include "cxdbg_line_table.hpp"

namespace cx::debug {

// Build the DAP breakpointLocations response body from an owned line table.
// DAP source lines and columns use the adapter's zero-based coordinate space;
// LineTable records are one-based. A missing column requests all columns.
// The source path is matched exactly against the local table identity.
Json dap_breakpoint_locations(const LineTable& table,
                              const std::string& source_path,
                              std::uint32_t start_line,
                              std::uint32_t end_line,
                              std::optional<std::uint32_t> start_column = std::nullopt,
                              std::optional<std::uint32_t> end_column = std::nullopt);

} // namespace cx::debug
