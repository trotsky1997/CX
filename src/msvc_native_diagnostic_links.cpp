// SPDX-License-Identifier: Apache-2.0
#include "msvc_native_diagnostic_links.hpp"
#include "msvc_backend.hpp"
#include "msvc_linker_diagnostic_context.hpp"

#include <charconv>
#include <regex>
#include <map>
#include <sstream>

namespace cx::msvc {
namespace {

string trim(const string& value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

int coordinate(const string& value) {
    int n = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), n);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size() && n > 0 ? n : 0;
}

string resolved(const Path& name, const Path& directory) {
    if (name.empty()) return {};
    return u8((directory / name).lexically_normal());
}

void add_source_link(Json& row, const NativeDiagnosticContext& context) {
    if (!row.contains("source") || !row.contains("line")) return;
    const string source = row.at("source").get<string>();
    const int line = row.at("line").get<int>();
    const int column = row.at("column").get<int>();
    const NativeDiagnosticSourceLink* match = nullptr;
    for (const auto& link : context.source_links) {
        if (link.generated.empty() || link.original.empty() || link.generated_line <= 0 ||
            link.original_line <= 0 || link.generated_column < 0 || link.original_column < 0)
            continue;
        if (resolved(link.generated, context.directory) != source ||
            link.generated_line != line || link.generated_column != column)
            continue;
        // Conflicting explicit mappings are ambiguous. Keep the native location.
        if (match && (resolved(match->original, context.directory) != resolved(link.original, context.directory) ||
                      match->original_line != link.original_line || match->original_column != link.original_column))
            return;
        match = &link;
    }
    if (match) {
        row["original"] = {{"source", resolved(match->original, context.directory)},
                           {"line", match->original_line}, {"column", match->original_column}};
    }
}

Json parse_row(const string& raw, const NativeDiagnosticContext& context) {
    // Match the severity delimiter after the prefix. A drive colon is part
    // of the prefix, and colons in the diagnostic message remain untouched.
    static const std::regex diagnostic(
        R"(^\s*(.*?)\s*:\s*(fatal error|error|warning|note|remark)(?:\s+((?:C|LNK)[0-9]{4,5}))?\s*:\s*(.*)$)");
    static const std::regex location(R"(^(.*)\(([0-9]+)(?:,\s*([0-9]+))?\)$)");
    std::smatch m;
    if (!std::regex_match(raw, m, diagnostic)) return nullptr;
    const string prefix = trim(m[1].str());
    const string severity = m[2].str();
    const string code = m[3].str();
    // Preserve the complete raw line independently of structured message parsing.
    Json row = {{"raw", raw}, {"severity", severity}, {"message", m[4].str()}};
    if (!code.empty()) row["code"] = code;

    if (code.starts_with("LNK")) {
        const Json parsed = linker_diagnostic_context(raw, context.directory);
        if (parsed.contains("records") && parsed.at("records").is_array()) {
            for (const auto& entry : parsed.at("records")) {
                if (!entry.is_object() || !entry.contains("code") || entry.at("code") != code) continue;
                for (const char* key : {"path", "archiveMember", "symbol"})
                    if (entry.contains(key)) row[key] = entry.at(key);
                break;
            }
        }
    } else {
        std::smatch loc;
        if (std::regex_match(prefix, loc, location)) {
            const string file = trim(loc[1].str());
            const int line = coordinate(loc[2].str());
            const int column = loc[3].matched ? coordinate(loc[3].str()) : 0;
            if (!file.empty()) {
                row["source"] = resolved(path(file), context.directory);
                if (line) {
                    row["line"] = line;
                    row["column"] = column;
                }
            }
        }
    }
    if (!context.unit.empty()) row["unit"] = resolved(context.unit, context.directory);
    if (!context.target.empty()) row["target"] = context.target;
    add_source_link(row, context);
    return row;
}

} // namespace

Json native_diagnostic_links(const string& captured, const NativeDiagnosticContext& context) {
    Json records = Json::array();
    // Reuse the ordinary MSVC parser for optional source/caret observations,
    // preserving the native parser's grouping and original-source mapping.
    Json compatible = Json::object();
    try { compatible = diagnostics(captured, context.directory); }
    catch (const internal::Failure& failure) {
        if (failure.code != "msvc-diagnostics-input-too-large" &&
            failure.code != "msvc-diagnostics-record-limit") throw;
    }
    std::multimap<string,const Json*> detail;
    if (compatible.contains("records")) for (const auto& row : compatible.at("records"))
        if (row.contains("raw")) detail.emplace(row.at("raw").get<string>(), &row);
    std::istringstream input(captured);
    string raw;
    bool have_primary = false;
    while (std::getline(input, raw)) {
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        Json row = parse_row(raw, context);
        if (row.is_null()) continue;
        const auto next = detail.find(raw);
        if (next != detail.end()) {
            for (const char* key : {"sourceLine", "caretLine", "caretStart", "caretLength"})
                if (next->second->contains(key)) row[key] = next->second->at(key);
            detail.erase(next);
        }
        if (row.at("severity") == "note" && have_primary) {
            auto& primary = records.back();
            if (!primary.contains("related")) primary["related"] = Json::array();
            primary["related"].push_back(std::move(row));
        } else {
            have_primary = row.at("severity") != "note";
            records.push_back(std::move(row));
        }
    }
    return {{"format", "cx-msvc-native-diagnostic-links/1"}, {"records", std::move(records)}};
}

} // namespace cx::msvc
