// SPDX-License-Identifier: Apache-2.0
#include "msvc_linker_diagnostic_context.hpp"

#include <cstddef>
#include <regex>
#include <string>
#include <utility>

namespace cx::msvc {
namespace {

constexpr std::size_t max_input_bytes = 16U * 1024U * 1024U;
constexpr std::size_t max_records = 100000U;

struct ParsedLine {
    bool matched = false;
    std::string artifact;
    std::string archive_member;
    std::string severity;
    std::string code;
    std::string message;
};

ParsedLine parse_line(const std::string& line) {
    // MSVC commonly emits either "file.obj : error LNKxxxx: ..." or
    // "library.lib(member.obj) : error LNKxxxx: ...". Keep the severity and
    // message language independent; only the stable LNK number is interpreted.
    static const std::regex diagnostic(
        R"(^\s*(.*?)\s*:\s*(fatal error|error|warning|note)\s+(LNK[0-9]+)\s*:\s*(.*)$)",
        std::regex::ECMAScript);
    static const std::regex archive_member(
        R"(^(.+\.lib)\(([^()]*)\)$)", std::regex::ECMAScript | std::regex::icase);
    static const std::regex object_file(
        R"(^.+\.obj$)", std::regex::ECMAScript | std::regex::icase);

    std::smatch match;
    ParsedLine parsed;
    if (!std::regex_match(line, match, diagnostic)) return parsed;

    parsed.matched = true;
    parsed.artifact = match[1].str();
    parsed.severity = match[2].str();
    parsed.code = match[3].str();
    parsed.message = match[4].str();

    std::smatch artifact_match;
    if (std::regex_match(parsed.artifact, artifact_match, archive_member)) {
        parsed.artifact = artifact_match[1].str();
        parsed.archive_member = artifact_match[2].str();
    } else if (!std::regex_match(parsed.artifact, object_file)) {
        // Libraries and other linker inputs are not source locations. Do not
        // turn them into paths merely because they precede the diagnostic.
        parsed.artifact.clear();
    }
    return parsed;
}

bool unresolved_symbol_diagnostic(const ParsedLine& parsed) {
    return parsed.code == "LNK2001" || parsed.code == "LNK2019" ||
           parsed.code == "LNK2028" || parsed.code == "LNK2031";
}

Json make_record(const ParsedLine& parsed, const std::string& raw,
                 const Path& directory, std::size_t index) {
    Json record = Json::object();
    record["index"] = index;
    record["severity"] = parsed.severity;
    record["code"] = parsed.code;
    record["message"] = parsed.message;
    record["raw"] = raw;
    record["source"] = "compatibility-text";

    if (!parsed.artifact.empty()) {
        Path file_path = path(parsed.artifact);
        if (file_path.is_relative()) file_path = directory / file_path;
        record["path"] = u8(file_path.lexically_normal());
    }
    if (!parsed.archive_member.empty()) record["archiveMember"] = parsed.archive_member;

    if (unresolved_symbol_diagnostic(parsed)) {
        // Preserve the decorated spelling from the localized linker message.
        // The field is absent when the message does not contain the standard
        // English linker phrase, avoiding guesses about translated wording.
        static const std::regex symbol(
            R"(unresolved external symbol\s+(.+?)(?:\s+referenced in function|$))",
            std::regex::ECMAScript | std::regex::icase);
        std::smatch match;
        if (std::regex_search(parsed.message, match, symbol)) {
            record["symbol"] = match[1].str();
        }
    }
    return record;
}

} // namespace

Json linker_diagnostic_context(const string& text, const Path& directory) {
    if (text.size() > max_input_bytes) {
        fail("msvc-diagnostics-input-too-large", "MSVC diagnostic text exceeds 16 MiB");
    }

    Json records = Json::array();
    Json unparsed = Json::array();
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
        if (raw.empty()) continue;
        const ParsedLine parsed = parse_line(raw);
        if (!parsed.matched) {
            unparsed.push_back(raw);
            continue;
        }
        records.push_back(make_record(parsed, raw, directory, records.size()));
    }

    Json result = Json::object();
    result["format"] = "cx-msvc-linker-diagnostic-context/1";
    result["records"] = std::move(records);
    result["unparsed"] = std::move(unparsed);
    return result;
}

} // namespace cx::msvc
