// SPDX-License-Identifier: Apache-2.0
#include "msvc_module_batch_apply.hpp"

#include <algorithm>
#include <map>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void batch_error(const string& location, const string& message) {
    fail("msvc_module_batch_apply_input", location + ": " + message);
}

string identity(const Json& value, const Path& directory, const string& location) {
    if (!value.is_string()) batch_error(location, "expected a path string");
    const auto spelling = value.get<string>();
    if (spelling.empty() || spelling.find('\0') != string::npos ||
        spelling.find_first_of("\r\n") != string::npos)
        batch_error(location, "expected a nonempty single-line path");
    try {
        const auto input = path(spelling);
        return u8((input.is_absolute() ? input : directory / input).lexically_normal());
    } catch (const std::exception& e) {
        batch_error(location, e.what());
    }
}

void append_unique(Json& values, const Json& value) {
    for (const auto& existing : values)
        if (existing == value) return;
    values.push_back(value);
}

struct Declaration {
    Json unit;
    string source;
    string object;
    bool duplicate = false;
    std::vector<std::size_t> claims;
};

struct Match {
    string status = "unmatched";
    std::vector<std::size_t> candidates;
};

// Work on a copy so a conflicting record never partially updates a unit.
string enrich(Json& unit, const Json& record, const Path& directory) {
    const auto& providers = record.at("provides");
    if (providers.size() > 1) return "multiple named providers for one source";
    if (!providers.empty()) {
        const auto& provider = providers.at(0);
        if (unit.contains("name") && unit.at("name") != provider.at("name"))
            return "declared name differs from reported provider";
        unit["name"] = provider.at("name");
        if (!provider.at("interface").is_null()) {
            if (unit.contains("interface") && unit.at("interface") != provider.at("interface"))
                return "declared interface differs from reported provider";
            unit["interface"] = provider.at("interface");
        }
        if (!provider.at("bmi").is_null() && unit.contains("ifc") &&
            identity(unit.at("ifc"), directory, "unit.ifc") != provider.at("bmi").get<string>())
            return "declared IFC differs from reported provider BMI";
    }
    auto imports = unit.value("imports", Json::array());
    if (!imports.is_array()) batch_error("unit.imports", "expected an array");
    for (const auto& required : record.at("requires"))
        append_unique(imports, required.at("name"));
    unit["imports"] = std::move(imports);
    return {};
}

} // namespace

Json module_batch_apply(const Json& units, const Json& document, const Path& directory) {
    if (!units.is_array()) batch_error("units", "expected an array");
    const auto report = parse_dependency_report(document, directory);
    const auto& records = report.at("records");
    std::vector<Declaration> declarations;
    for (const auto& unit : units) {
        if (!unit.is_object() || !unit.contains("source"))
            batch_error("units", "each unit requires an explicit source");
        Declaration entry;
        entry.unit = unit;
        entry.source = identity(unit.at("source"), directory, "unit.source");
        if (unit.contains("object")) entry.object = identity(unit.at("object"), directory, "unit.object");
        declarations.push_back(std::move(entry));
    }
    std::stable_sort(declarations.begin(), declarations.end(),
        [](const Declaration& a, const Declaration& b) { return a.source < b.source; });
    std::map<string, std::vector<std::size_t>> sources, objects;
    for (std::size_t i = 0; i < declarations.size(); ++i) {
        sources[declarations[i].source].push_back(i);
        if (!declarations[i].object.empty()) objects[declarations[i].object].push_back(i);
    }
    Json diagnostics = Json::array();
    auto diagnostic = [&](const string& code, const string& message, Json source, Json index) {
        diagnostics.push_back(Json{{"severity", "error"}, {"code", code}, {"message", message},
                                  {"source", std::move(source)}, {"reportIndex", std::move(index)}});
    };
    for (const auto& [source, indices] : sources) {
        if (indices.size() < 2) continue;
        for (auto i : indices) declarations[i].duplicate = true;
        diagnostic("duplicate-source", "multiple declarations have the same source", source, nullptr);
    }
    for (const auto& [object, indices] : objects) {
        if (indices.size() < 2) continue;
        for (auto i : indices) declarations[i].duplicate = true;
        diagnostic("duplicate-object", "multiple declarations have the same object: " + object, nullptr, nullptr);
    }
    std::vector<Match> matches(records.size());
    for (std::size_t r = 0; r < records.size(); ++r) {
        const auto& record = records.at(r);
        auto& match = matches[r];
        const bool has_source = !record.at("source").is_null();
        const bool has_object = !record.at("primaryOutput").is_null();
        const string source = has_source ? record.at("source").get<string>() : string{};
        const string object = has_object ? record.at("primaryOutput").get<string>() : string{};
        const auto& index = has_source ? sources : objects;
        const string& key = has_source ? source : object;
        auto found = index.find(key);
        if ((!has_source && !has_object) || found == index.end()) {
            // An output belonging to another source is contradictory evidence.
            if (has_source && has_object && objects.contains(object)) {
                match.status = "conflict";
                diagnostic("identity-conflict", "reported source disagrees with declared object", source, r);
            } else {
                diagnostic("unmatched-report", "no declared unit matches the report identity", has_source ? Json(source) : Json(nullptr), r);
            }
            continue;
        }
        match.candidates = found->second;
        if (match.candidates.size() != 1 || declarations[match.candidates[0]].duplicate) {
            match.status = "ambiguous";
            diagnostic("ambiguous-report", "report identity refers to duplicate declarations", has_source ? Json(source) : Json(nullptr), r);
            continue;
        }
        const auto i = match.candidates[0];
        if (has_object && ((!declarations[i].object.empty() && declarations[i].object != object) ||
            (objects.contains(object) && objects.at(object)[0] != i))) {
            match.status = "conflict";
            diagnostic("identity-conflict", "reported primary output disagrees with declared object", has_source ? Json(source) : Json(nullptr), r);
            continue;
        }
        match.status = "pending";
        declarations[i].claims.push_back(r);
    }

    Json output_units = Json::array();
    for (auto& entry : declarations) {
        Json applied = entry.unit;
        Json report_index = nullptr;
        string status;
        if (entry.duplicate) {
            status = "ambiguous";
        } else if (entry.claims.empty()) {
            status = "unmatched";
            diagnostic("unmatched-unit", "no report matches the declared unit", entry.source, nullptr);
        } else if (entry.claims.size() > 1) {
            status = "ambiguous";
            for (auto r : entry.claims) {
                matches[r].status = "ambiguous";
                diagnostic("duplicate-report", "multiple reports match the same unit", entry.source, r);
            }
        } else {
            const auto r = entry.claims[0];
            const auto& record = records.at(r);
            Json candidate = entry.unit;
            const auto conflict = enrich(candidate, record, directory);
            if (!conflict.empty()) {
                status = matches[r].status = "conflict";
                diagnostic("declaration-conflict", conflict, entry.source, r);
            } else {
                status = matches[r].status = "matched";
                candidate["dependencyFacts"] = record;
                candidate["dependencyReportSchema"] = report.at("schema");
                applied = std::move(candidate);
                report_index = r;
            }
        }
        output_units.push_back(Json{{"source", entry.source}, {"unit", std::move(applied)},
                                    {"status", status}, {"reportIndex", std::move(report_index)}});
    }
    Json output_reports = Json::array();
    for (std::size_t r = 0; r < records.size(); ++r) {
        const auto& record = records.at(r);
        output_reports.push_back(Json{{"index", r}, {"status", matches[r].status},
            {"source", record.at("source")}, {"primaryOutput", record.at("primaryOutput")}});
    }
    const char* status = diagnostics.empty() ? "ready" : "error";
    return Json{{"format", "cx-msvc-module-batch-apply/1"}, {"status", status},
                {"units", std::move(output_units)}, {"reports", std::move(output_reports)},
                {"diagnostics", std::move(diagnostics)}, {"report", report}};
}

} // namespace cx::msvc
