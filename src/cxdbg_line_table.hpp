// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug {

// Mapping records are supplied by the owner of a compiled project artifact.
// This API does not inspect executables or debug information.
struct LineRecord {
    std::string module;
    std::uint64_t section_offset = 0;
    std::uint64_t length = 0;
    std::string source_path;
    std::uint32_t line = 0;       // one-based
    std::uint32_t column = 0;     // one-based
    std::optional<std::uint32_t> inline_depth;
};

struct Location {
    std::string module;
    std::uint64_t section_offset = 0;
    std::uint64_t length = 0;
    std::string source_path;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::optional<std::uint32_t> inline_depth;
};

struct LineQuery {
    std::string module;
    std::string source_path;
    std::uint32_t line = 0;
    std::optional<std::uint32_t> column;
};

// Callback maps an input-language source location to its Cpp2 source location.
// Return nullopt when no unambiguous mapping exists.
using Cpp2SourceMap = std::function<std::optional<LineQuery>(const LineQuery&)>;

class LineTable {
public:
    // Records with zero length, empty identities/paths, zero line/column, or
    // overflowing offset ranges are rejected. Exact duplicate records are
    // accepted once. Overlapping non-identical records in the same module are
    // rejected, making every offset lookup deterministic.
    bool add(const LineRecord& record, std::string* error = nullptr);
    std::size_t add(const std::vector<LineRecord>& records,
                    std::vector<std::string>* errors = nullptr);
    void unload_module(std::string_view module);
    void clear();

    std::optional<Location> offset_to_line(std::string_view module,
                                           std::uint64_t section_offset) const;
    std::vector<Location> line_to_offsets(const LineQuery& query,
                                          const Cpp2SourceMap& cpp2_map = {}) const;
    std::size_t size() const noexcept { return records_.size(); }
    const std::vector<LineRecord>& records() const noexcept{return records_;}

private:
    std::vector<LineRecord> records_;
};

} // namespace cx::debug
