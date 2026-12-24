// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_line_table.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cx::debug {

enum class CodeViewLineError {
    none,
    invalid_argument,
    truncated,
    malformed_subsection,
    unsupported_subsection,
    missing_string_table,
    missing_file_checksums,
    missing_file_name,
    unsupported_checksum_kind,
    unsupported_line_flags,
    missing_section_mapping,
    unmapped_section_range,
    limit_exceeded
};

struct CodeViewLimits {
    std::size_t max_bytes = 16 * 1024 * 1024;
    std::size_t max_subsections = 4096;
    std::size_t max_files = 65536;
    std::size_t max_lines = 1'000'000;
    std::size_t max_string_bytes = 1024 * 1024;
};

struct CodeViewLine {
    std::uint16_t section = 0;
    std::uint32_t section_offset = 0;
    std::uint32_t length = 0;
    std::string source_path;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    bool column_known = false;
};

struct CodeViewLineResult {
    CodeViewLineError error = CodeViewLineError::none;
    std::size_t error_offset = 0;
    std::string message;
    std::vector<CodeViewLine> lines;
    explicit operator bool() const noexcept { return error == CodeViewLineError::none; }
};

// Parses a bounded sequence of C13 subsection headers and payloads from bytes
// supplied by the caller. Checksum bytes are structurally consumed only; no
// checksum is computed or verified. A successful result may contain no lines.
CodeViewLineResult parse_codeview_c13_lines(
    const std::uint8_t* bytes, std::size_t size,
    const CodeViewLimits& limits = {},
    std::span<const std::uint8_t> global_strings = {});

struct CodeViewSectionMapping {
    std::uint16_t section = 0;
    std::uint64_t rva = 0;
    std::uint64_t size = 0;
};

struct CodeViewConversionResult {
    CodeViewLineError error = CodeViewLineError::none;
    std::size_t line_index = 0;
    std::string message;
    std::vector<LineRecord> records;
    explicit operator bool() const noexcept { return error == CodeViewLineError::none; }
};

// Converts section-relative records to LineRecord.section_offset (RVA). Every
// line must fit wholly inside exactly one explicitly supplied mapping for its
// section. Module identity is also caller supplied.
CodeViewConversionResult codeview_lines_to_records(
    const std::vector<CodeViewLine>& lines,
    const std::vector<CodeViewSectionMapping>& mappings,
    const std::string& module);

} // namespace cx::debug
