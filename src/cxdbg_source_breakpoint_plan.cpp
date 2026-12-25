// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_source_breakpoint_plan.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace cx::debug {
namespace {

std::string normalize_source_path(std::string_view path) {
    std::string slashed;
    slashed.reserve(path.size());
    for (char ch : path) slashed.push_back(ch == '\\' ? '/' : ch);

    const bool drive_root = slashed.size() >= 3 &&
        ((slashed[0] >= 'A' && slashed[0] <= 'Z') || (slashed[0] >= 'a' && slashed[0] <= 'z')) &&
        slashed[1] == ':' && slashed[2] == '/';
    const bool absolute = drive_root || (!slashed.empty() && slashed.front() == '/');
    std::vector<std::string> parts;
    // Keep the drive prefix outside the components so '..' cannot remove it.
    std::size_t pos = drive_root ? 3 : 0;
    while (pos < slashed.size()) {
        while (pos < slashed.size() && slashed[pos] == '/') ++pos;
        const std::size_t begin = pos;
        while (pos < slashed.size() && slashed[pos] != '/') ++pos;
        if (begin == pos) continue;
        std::string part = slashed.substr(begin, pos - begin);
        if (part == ".") continue;
        if (part == ".." && !parts.empty() && parts.back() != "..") {
            parts.pop_back();
        } else if (part != ".." || !absolute) {
            parts.push_back(std::move(part));
        }
    }

    std::string result = drive_root ? slashed.substr(0, 3) : absolute ? "/" : "";
    for (const auto& part : parts) {
        if (!result.empty() && result.back() != '/') result.push_back('/');
        result += part;
    }
    return result;
}

} // namespace

SourceBreakpointPlan plan_source_breakpoint(
    const LineTable& table, std::string_view source_path,
    std::uint32_t requested_line, bool exact, std::string_view module) {
    SourceBreakpointPlan plan;
    plan.requested_line = requested_line;
    plan.exact = exact;
    if (requested_line == 0 || source_path.empty()) return plan;

    const std::string wanted_path = normalize_source_path(source_path);
    for(const auto& record:table.records()){
        if((!module.empty()&&record.module!=module)||normalize_source_path(record.source_path)!=wanted_path||
            record.line<requested_line||(exact&&record.line!=requested_line))continue;
        if(!plan.selected_line||record.line<plan.selected_line){plan.selected_line=record.line;plan.locations.clear();}
        if(record.line==plan.selected_line)plan.locations.push_back({record.module,record.section_offset,record.length,
            record.source_path,record.line,record.column,record.inline_depth});
    }
    if(plan.selected_line){
        plan.ambiguous=plan.locations.size()>1;
        plan.source_path=plan.locations.front().source_path;
    }
    return plan;
}

} // namespace cx::debug
