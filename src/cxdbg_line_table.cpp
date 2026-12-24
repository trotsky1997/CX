// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_line_table.hpp"

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace cx::debug {
namespace {

bool same_record(const LineRecord& a, const LineRecord& b) {
    return a.module == b.module && a.section_offset == b.section_offset &&
           a.length == b.length && a.source_path == b.source_path &&
           a.line == b.line && a.column == b.column && a.inline_depth == b.inline_depth;
}

bool overlaps(const LineRecord& a, const LineRecord& b) {
    // Caller has already checked that both exclusive ends are representable.
    return a.section_offset < b.section_offset + b.length &&
           b.section_offset < a.section_offset + a.length;
}

Location to_location(const LineRecord& record) {
    return {record.module, record.section_offset, record.length, record.source_path,
            record.line, record.column, record.inline_depth};
}

} // namespace

bool LineTable::add(const LineRecord& record, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (record.module.empty() || record.source_path.empty()) return fail("module and source path must be non-empty");
    if (record.line == 0 || record.column == 0) return fail("line and column are one-based");
    if (record.length == 0) return fail("record length must be non-zero");
    if (record.length > std::numeric_limits<std::uint64_t>::max() - record.section_offset)
        return fail("offset range overflows");
    for (const auto& current : records_) {
        if (same_record(current, record)) {
            if (error) error->clear();
            return true;
        }
        if (current.module == record.module && overlaps(current, record))
            return fail("overlapping records in module");
    }
    records_.push_back(record);
    std::sort(records_.begin(), records_.end(), [](const auto& a, const auto& b) {
        return std::tie(a.module, a.section_offset, a.length, a.source_path, a.line,
                        a.column, a.inline_depth) <
               std::tie(b.module, b.section_offset, b.length, b.source_path, b.line,
                        b.column, b.inline_depth);
    });
    if (error) error->clear();
    return true;
}

std::size_t LineTable::add(const std::vector<LineRecord>& records,
                           std::vector<std::string>* errors) {
    if (errors) errors->clear();
    std::size_t accepted = 0;
    for (const auto& record : records) {
        std::string error;
        if (add(record, &error)) ++accepted;
        else if (errors) errors->push_back(std::move(error));
    }
    return accepted;
}

void LineTable::unload_module(std::string_view module) {
    records_.erase(std::remove_if(records_.begin(), records_.end(), [&](const auto& record) {
        return record.module == module;
    }), records_.end());
}

void LineTable::clear() { records_.clear(); }

std::optional<Location> LineTable::offset_to_line(std::string_view module,
                                                   std::uint64_t section_offset) const {
    for (const auto& record : records_) {
        if (record.module != module || section_offset < record.section_offset) continue;
        if (section_offset - record.section_offset < record.length) return to_location(record);
    }
    return std::nullopt;
}

std::vector<Location> LineTable::line_to_offsets(const LineQuery& query,
                                                  const Cpp2SourceMap& cpp2_map) const {
    LineQuery effective = query;
    if (cpp2_map) {
        auto mapped = cpp2_map(query);
        if (!mapped) return {};
        effective = std::move(*mapped);
    }
    std::vector<Location> result;
    if (effective.line == 0 || effective.source_path.empty()) return result;
    for (const auto& record : records_) {
        if ((!effective.module.empty() && record.module != effective.module) ||
            record.source_path != effective.source_path || record.line != effective.line ||
            (effective.column && record.column != *effective.column)) continue;
        result.push_back(to_location(record));
    }
    return result;
}

} // namespace cx::debug
