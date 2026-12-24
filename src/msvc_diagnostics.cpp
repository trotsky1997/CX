// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"

#include <cstddef>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>

namespace cx::msvc {
namespace {

constexpr std::size_t max_input_bytes = 16U * 1024U * 1024U;
constexpr std::size_t max_records = 100000U;

struct ParsedLine {
    bool matched = false;
    bool has_location = false;
    std::string file;
    std::string line;
    std::string column;
    std::string severity;
    std::string code;
    std::string message;
};

ParsedLine parse_line(const std::string& text) {
    static const std::regex located(
        R"(^(.+)\(([0-9]+)(?:,([0-9]+))?\)\s*:\s*(fatal error|error|warning|note)(?:\s+((?:C|LNK|RC)[0-9]+))?\s*:\s*(.*)$)",
        std::regex::ECMAScript);
    static const std::regex colon_located(
        R"(^((?:[A-Za-z]:)?[^:\r\n]+):([0-9]+)(?::([0-9]+))?\s*:\s*(fatal error|error|warning|note)(?:\s+((?:C|LNK|RC)[0-9]+))?\s*:\s*(.*)$)",
        std::regex::ECMAScript);
    static const std::regex unlocated(
        R"(^\s*(?:(LINK|RC|cl)\s*:\s*)?(fatal error|error|warning|note)(?:\s+((?:C|LNK|RC)[0-9]+))?\s*:\s*(.*)$)",
        std::regex::ECMAScript);

    std::smatch match;
    ParsedLine parsed;
    const bool parenthesized = std::regex_match(text, match, located);
    if (parenthesized || std::regex_match(text, match, colon_located)) {
        const auto filename = match[1].str();
        // A single-letter prefix followed by a colon is ambiguous with an
        // incomplete Windows drive path and does not identify a source file.
        if (!parenthesized && filename.size() == 1 &&
            ((filename[0] >= 'A' && filename[0] <= 'Z') ||
             (filename[0] >= 'a' && filename[0] <= 'z'))) return parsed;
        parsed.matched = true;
        parsed.has_location = true;
        parsed.file = filename;
        parsed.line = match[2].str();
        if (match[3].matched) parsed.column = match[3].str();
        parsed.severity = match[4].str();
        if (match[5].matched) parsed.code = match[5].str();
        parsed.message = match[6].str();
        return parsed;
    }
    if (std::regex_match(text, match, unlocated)) {
        parsed.matched = true;
        parsed.severity = match[2].str();
        if (match[3].matched) parsed.code = match[3].str();
        parsed.message = match[4].str();
    }
    return parsed;
}

// Accept a single contiguous underline containing exactly one caret.
// Whitespace may surround the underline, but cannot split it.
bool parse_caret(std::string_view text, std::size_t& start, std::size_t& length) {
    std::size_t pos = 0;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    start = pos;
    bool have_caret = false;
    while (pos < text.size() && (text[pos] == '~' || text[pos] == '^')) {
        if (text[pos] == '^') {
            if (have_caret) return false;
            have_caret = true;
        }
        ++pos;
    }
    length = pos - start;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    return have_caret && pos == text.size();
}

std::optional<std::string_view> excerpt_after_gutter(std::string_view text, std::string_view line) {
    const auto bar = text.find('|');
    if (bar == std::string_view::npos) return std::nullopt;
    auto number = text.substr(0, bar);
    while (!number.empty() && (number.front() == ' ' || number.front() == '\t')) number.remove_prefix(1);
    while (!number.empty() && (number.back() == ' ' || number.back() == '\t')) number.remove_suffix(1);
    if (number != line) return std::nullopt;
    auto excerpt = text.substr(bar + 1);
    if (!excerpt.empty() && excerpt.front() == ' ') excerpt.remove_prefix(1);
    return excerpt;
}

bool printable_ascii(std::string_view text) {
    for (unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7e) return false;
    }
    return true;
}

Json make_record(const ParsedLine& parsed, const std::string& raw,
                 const Path& directory, std::size_t index) {
    Json record = Json::object();
    record["index"] = index;
    record["severity"] = parsed.severity;
    record["message"] = parsed.message;
    record["raw"] = raw;
    record["source"] = "compatibility-text";
    if (!parsed.code.empty()) record["code"] = parsed.code;
    if (parsed.has_location) {
        Path file_path = path(parsed.file);
        const bool drive_absolute = parsed.file.size() >= 3 &&
            ((parsed.file[0] >= 'A' && parsed.file[0] <= 'Z') ||
             (parsed.file[0] >= 'a' && parsed.file[0] <= 'z')) &&
            parsed.file[1] == ':' && (parsed.file[2] == '/' || parsed.file[2] == '\\');
        if (file_path.is_relative() && !drive_absolute) file_path = directory / file_path;
        record["path"] = u8(file_path.lexically_normal());
        record["line"] = parsed.line;
        if (!parsed.column.empty()) record["column"] = parsed.column;
    }
    return record;
}

} // namespace

Json diagnostics(const string& text, const Path& directory) {
    if (text.size() > max_input_bytes) {
        fail("msvc-diagnostics-input-too-large", "MSVC diagnostic text exceeds 16 MiB");
    }

    Json records = Json::array();
    Json unparsed = Json::array();
    std::size_t previous_diagnostic = 0;
    bool has_previous_diagnostic = false;
    // Only the two physical lines immediately after a located record can
    // form its excerpt. Keep them in unparsed as in the original interface.
    enum class ExcerptState { None, Source, Marker };
    ExcerptState excerpt_state = ExcerptState::None;
    std::size_t excerpt_record = 0;
    std::string excerpt_source;
    std::size_t offset = 0;
    std::size_t count = 0;

    while (offset < text.size()) {
        const std::size_t newline = text.find('\n', offset);
        const std::size_t end = newline == string::npos ? text.size() : newline;
        std::string raw = text.substr(offset, end - offset);
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        offset = newline == string::npos ? text.size() : newline + 1;

        if (++count > max_records) {
            fail("msvc-diagnostics-record-limit", "MSVC diagnostic text exceeds 100000 lines");
        }
        if (raw.empty()) {
            excerpt_state = ExcerptState::None;
            continue;
        }

        const ParsedLine parsed = parse_line(raw);
        if (!parsed.matched) {
            unparsed.push_back(raw);
            std::size_t start = 0;
            std::size_t length = 0;
            if (excerpt_state == ExcerptState::Source &&
                raw.find_first_not_of(" \t") != std::string::npos &&
                !parse_caret(raw, start, length)) {
                excerpt_source = raw;
                excerpt_state = ExcerptState::Marker;
            } else {
                if (excerpt_state == ExcerptState::Marker) {
                    Json& record = records[excerpt_record];
                    std::string_view source = excerpt_source, marker = raw;
                    const auto numbered_source = excerpt_after_gutter(source, record.at("line").get_ref<const string&>());
                    const auto gutter_marker = excerpt_after_gutter(marker, "");
                    if (numbered_source && gutter_marker) {
                        source = *numbered_source;
                        marker = *gutter_marker;
                    }
                    if (parse_caret(marker, start, length)) {
                        record["sourceLine"] = std::string(source);
                        record["caretLine"] = std::string(marker);
                        if (printable_ascii(source) && printable_ascii(marker)) {
                            record["caretStart"] = start;
                            record["caretLength"] = length;
                        }
                    }
                }
                excerpt_state = ExcerptState::None;
            }
            continue;
        }
        const std::size_t index = records.size();
        Json record = make_record(parsed, raw, directory, index);
        if (parsed.severity == "note" && has_previous_diagnostic) {
            record["relatedTo"] = previous_diagnostic;
        } else if (parsed.severity != "note") {
            previous_diagnostic = index;
            has_previous_diagnostic = true;
        }
        records.push_back(std::move(record));
        excerpt_record = index;
        excerpt_state = parsed.has_location ? ExcerptState::Source : ExcerptState::None;
    }

    Json result = Json::object();
    result["format"] = "cx-msvc-diagnostics/1";
    result["records"] = std::move(records);
    result["unparsed"] = std::move(unparsed);
    return result;
}

} // namespace cx::msvc
