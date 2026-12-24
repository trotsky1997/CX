// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"
#include "detail.hpp"
namespace cx::analyzer {
void Context::semantic(const Json& report, const Material& material) {
    if (detail::text(report, "columnUnit") != "byte" || !report.contains("types") || !report.at("types").is_array() ||
        !report.contains("observations") || !report.at("observations").is_array()) throw Error("invalid_semantic_report", "CXC semantic facts require byte columns, types and observations");
    if (report.at("types").size() > limits_.records || report.at("observations").size() > limits_.records) throw Error("record_limit", "CXC semantic report exceeds the analyzer budget");
    if (report.contains("snapshot") && report.at("snapshot") != snapshot_) { limitation("stale_snapshot", "Semantic material carries another snapshot", material); return; }
    std::map<std::string, Json> table;
    for (const auto& type : report.at("types")) {
        if (!type.is_object() || !type.contains("id") || (!type.at("id").is_number_integer() && !type.at("id").is_string()) || detail::text(type, "spelling").empty()) continue;
        const auto key = type.at("id").dump();
        if (!table.emplace(key, type).second) throw Error("duplicate_report_type", "Type identity is ambiguous inside this material");
    }
    const Json unit = report.contains("unit") ? report.at("unit") : Json(nullptr);
    const auto type = [&](const Json& row, const char* field) -> Json {
        if (!row.contains(field) || row.at(field).is_null()) return nullptr;
        const auto found = table.find(row.at(field).dump());
        if (found == table.end()) { limitation("unknown_type", "An observation refers to a type absent from this material", material); return nullptr; }
        Json result{{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"origin", "cxc.editor-facts.v1"},
            {"spelling", found->second.at("spelling")}, {"reportTypeId", row.at(field)}, {"reportUnit", unit}, {"materialId", material.id}, {"typeRecord", found->second}};
        if (found->second.contains("kind")) result["typeKind"] = found->second.at("kind");
        if (std::string(field) == "expected" && row.contains("expectedContext")) result["expectedContext"] = row.at("expectedContext");
        return result;
    };
    for (const auto& row : report.at("observations")) {
        if (observations_.size() >= limits_.records) { limitation("record_limit", "Type observations were bounded", material); break; }
        std::optional<Point> location;
        std::size_t length = 0;
        const char* range_meaning = "compiler-source-point";
        if (detail::text(row, "extent") == "byte-range") {
            if (!row.contains("range") || !row.at("range").is_object()) {
                limitation("missing_physical_range", "Compiler byte-range observation has no physical range", material);
                continue;
            }
            const auto& range = row.at("range");
            const auto physical_source = detail::source(detail::text(range, "file"), material.directory);
            const auto found = documents_.find(physical_source);
            if (found != documents_.end() && range.contains("beginByte") &&
                detail::natural(range.at("beginByte")) && range.contains("endByte") &&
                detail::natural(range.at("endByte"))) {
                const auto begin = range.at("beginByte").get<std::uint64_t>();
                const auto end = range.at("endByte").get<std::uint64_t>();
                const auto& document = found->second;
                const auto boundary = [&](std::uint64_t offset) {
                    return offset == document.text.size() || (offset < document.text.size() &&
                        (static_cast<unsigned char>(document.text[static_cast<std::size_t>(offset)]) & 0xc0) != 0x80);
                };
                if (begin < end && boundary(begin) && boundary(end)) {
                    const auto start = static_cast<std::size_t>(begin);
                    location = Point{physical_source, start, document.version,
                        detail::location(document.text, start, physical_source)};
                    length = static_cast<std::size_t>(end - begin);
                    range_meaning = "compiler-identifier-byte-range";
                }
            }
            if (!location) {
                limitation("unbound_physical_range", "The physical compiler range is not in an explicit owned document", material);
                continue;
            }
        } else {
            location = point(row, material.directory);
            if (!location) {
                limitation("unbound_source_point", "Semantic point is not in an explicit owned document at an exact byte boundary", material);
                continue;
            }
        }
        Json observation{{"source", location->source}, {"offset", location->offset}, {"length", length}, {"location", location->location},
            {"version", location->version}, {"snapshot", snapshot_}, {"computed", type(row, "computed")}, {"declared", type(row, "declared")},
            {"expected", type(row, "expected")}, {"provenance", provenance(material, unit)}, {"rangeMeaning", range_meaning}};
        for (const char* field : {"name", "entity", "kind", "expectedContext"}) if (row.contains(field)) observation[field] = row.at(field);
        if (row.contains("callContext") && row.at("callContext").is_object()) {
            auto call = row.at("callContext");
            call["returnType"] = type(call, "returnType");
            if (call.contains("parameters") && call.at("parameters").is_array()) {
                if (call.at("parameters").size() > 1024) throw Error("record_limit", "Call parameters exceed the analyzer budget");
                for (auto& parameter : call["parameters"]) if (parameter.is_object()) parameter["type"] = type(parameter, "type");
            }
            call["reportUnit"] = unit; observation["callContext"] = std::move(call);
        }
        if (row.contains("constraintContext") && row.at("constraintContext").is_object()) {
            observation["constraintContext"] = row.at("constraintContext");
            observation["constraintContext"]["reportUnit"] = unit;
            observation["constraintContext"]["satisfiability"] = "unavailable";
        }
        if (row.contains("danglingReferenceReturn") && row.at("danglingReferenceReturn").is_object()) observation["ownershipContext"] = row.at("danglingReferenceReturn");
        if (row.contains("conversion") && row.at("conversion").is_object()) reason({{"kind", "compiler-conversion-domain"},
            {"source", location->source}, {"offset", location->offset}, {"basis", row.at("conversion")}, {"provenance", provenance(material, unit)}, {"provesCppTypeError", false}});
        observations_.push_back(std::move(observation));
    }
}
void Context::editor_facts(const Json& report, const Material& material) {
    if (!report.contains("snapshot") || report.at("snapshot") != snapshot_) { limitation("stale_snapshot", "Editor facts require the current analyzer snapshot", material); return; }
    if (!report.contains("documents") || !report.at("documents").is_object()) throw Error("invalid_editor_report", "Bound editor facts require documents");
    for (const auto& [name, facts] : report.at("documents").items()) {
        const auto source = detail::source(name, material.directory);
        const auto found = documents_.find(source);
        if (found == documents_.end() || !facts.is_object() || !facts.contains("version") || facts.at("version") != found->second.version ||
            !facts.contains("sourceText") || facts.at("sourceText") != found->second.text) { limitation("stale_source", "Editor fact document is not exactly bound to the owned snapshot", material); continue; }
        for (const char* field : {"types", "nativeContexts"}) if (facts.contains(field) && facts.at(field).is_array()) for (const auto& row : facts.at(field)) {
            if (observations_.size() >= limits_.records) { limitation("record_limit", "Editor type observations were bounded", material); return; }
            if (!row.is_object() || !row.contains("range") || !row.at("range").is_object() || !row.at("range").contains("start") || !row.at("range").contains("end")) continue;
            const auto start = detail::utf16_point(found->second.text, row.at("range").at("start")), end = detail::utf16_point(found->second.text, row.at("range").at("end"));
            if (!start || !end || *end < *start) { limitation("unknown_range", "Editor observation is outside exact current UTF-16 boundaries", material); continue; }
            Json observation{{"source", source}, {"offset", *start}, {"length", *end - *start}, {"version", found->second.version}, {"snapshot", snapshot_},
                {"location", detail::location(found->second.text, *start, source)}, {"computed", nullptr}, {"declared", nullptr}, {"expected", nullptr}, {"provenance", provenance(material)}};
            for (const char* key : {"computed", "declared", "expected"}) if (row.contains(key) && detail::native_type(row.at(key))) observation[key] = row.at(key);
            const auto& metadata = row.contains("cx") && row.at("cx").is_object() ? row.at("cx") : row;
            for (const char* key : {"callContext", "constraintContext", "ownershipContext", "expectedContext", "rangeMeaning"}) if (metadata.contains(key)) observation[key] = metadata.at(key);
            if (observation.contains("constraintContext") && observation.at("constraintContext").is_object()) observation["constraintContext"]["satisfiability"] = "unavailable";
            observations_.push_back(std::move(observation));
        }
    }
}
void Context::compiler_diagnostics(const Json& row, const Material& material) {
    if (detail::text(row, "kind") != "diagnostic" || !row.contains("facts") || !row.at("facts").is_array()) return;
    const auto location = row.contains("location") && detail::text(row.at("location"), "columnUnit") == "byte" ? point(row.at("location"), material.directory) : std::nullopt;
    if (!location) { limitation("unbound_diagnostic", "Compiler diagnostic has no exact current owned source point", material); return; }
    const auto severity = detail::text(row, "severity");
    if (row.at("facts").size() > limits_.records) throw Error("record_limit", "Compiler diagnostic facts exceed analyzer budget");
    if (severity != "error" && severity != "fatal" && severity != "warning" && severity != "note") return;
    for (const auto& fact : row.at("facts")) {
        if (detail::text(fact, "kind") != "conversion" || detail::text(fact, "actualType").empty() || detail::text(fact, "expectedType").empty()) continue;
        const auto native = [&](const char* field) { return Json{{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"origin", "cxc.diagnostic-facts.v1"}, {"spelling", fact.at(field)}, {"materialId", material.id}}; };
        if (observations_.size() < limits_.records) observations_.push_back({{"source", location->source}, {"offset", location->offset}, {"length", 0}, {"location", location->location},
            {"version", location->version}, {"snapshot", snapshot_}, {"computed", native("actualType")}, {"declared", nullptr}, {"expected", native("expectedType")}, {"provenance", provenance(material)}});
        const auto message = detail::text(row, "message");
        diagnostic(*location, material, "CxAanalyzer.compiler-type-mismatch", severity,
            message.empty() ? "CXC emitted a conversion diagnostic with actual and expected types" : message,
            {{"compilerSchema", "cxc.diagnostic-facts.v1"}, {"diagnosticId", row.value("id", Json{})}, {"conversion", fact},
             {"ruleBasis", "explicit-compiler-diagnostic-not-spelling-inequality"}});
    }
}
void Context::overloads(const Json& row, const Material& material) {
    if (detail::text(row, "kind") != "resolution") return;
    const auto location = row.contains("location") && detail::text(row.at("location"), "columnUnit") == "byte" ? point(row.at("location"), material.directory) : std::nullopt;
    if (!location) { limitation("unbound_overload", "Overload resolution has no exact current owned source point", material); return; }
    if (!row.contains("candidates") || !row.at("candidates").is_array() || row.at("candidates").size() > limits_.records) throw Error("invalid_overload", "Overload candidates require a bounded array");
    const auto outcome = detail::text(row, "outcome");
    Json context{{"outcome", outcome}, {"candidates", row.at("candidates")}, {"origin", "cxc.overload.v1"}};
    if (observations_.size() < limits_.records) observations_.push_back({{"source", location->source}, {"offset", location->offset}, {"length", 0}, {"location", location->location},
        {"version", location->version}, {"snapshot", snapshot_}, {"computed", nullptr}, {"declared", nullptr}, {"expected", nullptr}, {"callContext", context}, {"provenance", provenance(material)}});
    if (outcome == "ambiguous" || outcome == "no-viable-candidate") diagnostic(*location, material, "CxAanalyzer.compiler-overload-failure", "error",
        outcome == "ambiguous" ? "CXC reports ambiguous overload resolution" : "CXC reports no viable overload candidate", context);
    else reason({{"kind", "compiler-overload-selection"}, {"source", location->source}, {"offset", location->offset}, {"basis", context}, {"provenance", provenance(material)}});
}
}
