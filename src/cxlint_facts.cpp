#include "cxlint_facts.hpp"

#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace cx::lint {
namespace {

std::string string_field(const Json& object, std::string_view key) {
    if (!object.is_object()) return {};
    const auto it = object.find(std::string(key));
    if (it == object.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

Json location_field(const Json& diagnostic, std::string_view key) {
    if (!diagnostic.is_object()) return nullptr;
    const auto it = diagnostic.find(std::string(key));
    return it == diagnostic.end() ? Json(nullptr) : *it;
}

std::string category_for(std::string_view code, const Json& fact) {
    const auto kind = string_field(fact, "kind");
    if (kind == "conversion") return "conversion";
    if (kind == "constraint") return "constraint";
    if (kind == "deleted-copy" || kind == "function") return "ownership";
    if (code == "-Wunused-variable" || code == "-Wunused-parameter" ||
        code == "-Wunused-function" || code == "-Wunused" || code == "-Wshadow")
        return "unused-or-shadowing";
    if (code == "-Wconversion" || code == "-Wsign-conversion" ||
        code == "-Wnarrowing" || code == "-Wshorten-64-to-32")
        return "conversion";
    if (code == "-Wdeprecated-declarations" || code == "-Wdeprecated")
        return "deprecated";
    if (code == "-Werror" || code == "-Wfatal-errors") return "compiler-error";
    if (code.starts_with("-W")) return "compiler-warning";
    if (code.starts_with("CX")) return "cx-diagnostic";
    return "compiler-diagnostic";
}

void append_diagnostic(Json& output, std::set<std::tuple<std::string, std::string,
                        std::string, std::string, std::string>>& seen,
                       const Json& row) {
    if (!row.is_object()) return;
    const auto code = string_field(row, "code");
    const auto message = string_field(row, "message");
    if (code.empty() || message.empty()) return;

    const auto source = string_field(row, "source");
    const auto line = location_field(row, "line");
    const auto column = location_field(row, "column");
    std::string line_key = line.is_number() ? line.dump() : std::string{};
    std::string column_key = column.is_number() ? column.dump() : std::string{};
    const auto identity = std::make_tuple(code, source, line_key, column_key, message);
    if (!seen.insert(identity).second) return;

    Json finding = Json::object();
    finding["rule"] = code;
    finding["code"] = code;
    finding["message"] = message;
    finding["source"] = source;
    finding["severity"] = string_field(row, "severity");
    finding["category"] = category_for(code, location_field(row, "fact"));
    finding["line"] = line;
    finding["column"] = column;
    finding["columnUnit"] = location_field(row, "columnUnit");
    finding["provider"] = string_field(row, "provider") == "CXC" ? "CXC" : "compiler";
    finding["diagnostic"] = row;
    if (row.contains("displaySelection") && row["displaySelection"].is_object())
        finding["displaySelection"] = row["displaySelection"];
    output.push_back(std::move(finding));
}

} // namespace

Json compiler_findings(const Json& check_report) {
    Json output = Json::array();
    std::set<std::tuple<std::string, std::string, std::string, std::string, std::string>> seen;
    if (!check_report.is_object()) return output;

    const auto units_it = check_report.find("units");
    if (units_it != check_report.end() && units_it->is_array()) {
        for (const auto& unit : *units_it) {
            if (!unit.is_object()) continue;
            const auto diagnostics = unit.find("diagnostics");
            if (diagnostics == unit.end() || !diagnostics->is_array()) continue;
            for (const auto& row : *diagnostics) append_diagnostic(output, seen, row);
        }
    }
    const auto diagnostics = check_report.find("diagnostics");
    if (diagnostics != check_report.end() && diagnostics->is_array())
        for (const auto& row : *diagnostics) append_diagnostic(output, seen, row);
    return output;
}

std::vector<std::string> compiler_rule_ids() {
    return {"-Wconversion", "-Wdeprecated-declarations", "-Werror",
            "-Wfatal-errors", "-Wnarrowing", "-Wshadow", "-Wshorten-64-to-32",
            "-Wsign-conversion", "-Wunused", "-Wunused-function",
            "-Wunused-parameter", "-Wunused-variable"};
}

} // namespace cx::lint
