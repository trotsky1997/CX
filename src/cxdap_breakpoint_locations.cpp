// SPDX-License-Identifier: Apache-2.0
#include "cxdap_breakpoint_locations.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <tuple>

namespace cx::debug {

Json dap_breakpoint_locations(const LineTable& table,
                              const std::string& source_path,
                              std::uint32_t start_line,
                              std::uint32_t end_line,
                              std::optional<std::uint32_t> start_column,
                              std::optional<std::uint32_t> end_column) {
    Json result = Json::array();
    if (source_path.empty() || end_line < start_line) return result;

    // DAP positions are zero based; LineQuery and Location are one based.
    if (start_line == std::numeric_limits<std::uint32_t>::max() ||
        end_line == std::numeric_limits<std::uint32_t>::max()) return result;
    const auto first = start_line + 1;
    const auto last = end_line + 1;

    std::set<std::pair<std::uint32_t,std::uint32_t>> emitted;
    for(const auto& record:table.records()){
        if(record.source_path!=source_path||record.line<first||record.line>last||!record.column)continue;
        const auto line=record.line-1,column=record.column-1;
        if(line==start_line&&start_column&&column<*start_column)continue;
        if(line==end_line&&end_column&&column>*end_column)continue;
        emitted.emplace(line,column);
    }
    for(const auto& [line,column]:emitted)result.push_back({{"line",line},{"column",column}});
    return result;
}

} // namespace cx::debug
