// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_cpp2_fact_projection.hpp"
#include "cxlint_fact_import.hpp"
#include "editor_lint.hpp"
#include "cxlint_typed_rules.hpp"
#include "cxlint_nodiscard_contract.hpp"
#include "cxlint_noexcept_facts.hpp"
#include "cxlint_lifetime_rules.hpp"
#include <cx/core/source_line_index.hpp>
#include <limits>
#include <algorithm>
#include <map>
#include <optional>

namespace cx::editor {
namespace {
Json limitation(const char* code, const string& message) { return {{"code", code}, {"message", message}}; }
std::optional<std::size_t> byte_point(const string& text, const Json& point) {
    if (!point.is_object() || point.value("columnUnit", string{}) != "byte" ||
        !point.contains("line") || !point["line"].is_number_integer() || point["line"] <= 0 ||
        !point.contains("column") || !point["column"].is_number_integer() || point["column"] <= 0) return std::nullopt;
    const auto line = point["line"].get<std::uint64_t>(), column = point["column"].get<std::uint64_t>();
    std::size_t start = line == 1 && text.starts_with("\xef\xbb\xbf") ? 3 : 0;
    for (std::uint64_t current = 1; current < line; ++current) {
        const auto next = text.find('\n', start);
        if (next == string::npos) return std::nullopt;
        start = next + 1;
    }
    const auto end = text.find('\n', start);
    const auto limit = end == string::npos ? text.size() : end;
    if (column - 1 > limit - start) return std::nullopt;
    return start + static_cast<std::size_t>(column - 1);
}
string point_uri(const Json& point, const Path& directory) {
    if (!point.is_object() || !point.contains("file") || !point["file"].is_string()) return {};
    auto file = path(point["file"].get<string>());
    if (!file.is_absolute()) {
        if (directory.empty()) return {};
        file = directory / file;
    }
    return document_file_uri(file.lexically_normal());
}
std::optional<Json> current_position(const string& text,std::size_t offset) {
    auto checked=::cx::TextView::check(std::string_view(text));
    if(!checked)return std::nullopt;
    auto position=::cx::SourceLineIndexView(*checked).position_at(offset);
    if(!position)return std::nullopt;
    return Json{{"line",position->line},{"character",position->character}};
}
std::optional<Json> highlighted_range(const Json& row, const string& text, const Path& directory, const string& uri) {
    if (!row.contains("start") || !row.contains("end") || row.value("endInclusive", false) != true ||
        point_uri(row["start"], directory) != uri || point_uri(row["end"], directory) != uri) return std::nullopt;
    auto begin = byte_point(text, row["start"]), end = byte_point(text, row["end"]);
    if (!begin || !end || *begin > *end || *end >= text.size()) return std::nullopt;
    if ((static_cast<unsigned char>(text[*begin]) & 0xc0) == 0x80) return std::nullopt;
    auto exclusive = *end + 1;
    while (exclusive < text.size() && (static_cast<unsigned char>(text[exclusive]) & 0xc0) == 0x80) ++exclusive;
    const auto first = current_position(text, *begin), last = current_position(text, exclusive);
    if (!first || !last) return std::nullopt;
    return Json{{"start", *first}, {"end", *last}};
}
Json native_type(const string& spelling, const string& origin) {
    return {{"kind", "cx.native-type/1"}, {"spelling", spelling}, {"provider", "cxc"}, {"origin", origin}};
}
}
Json cxc_type_facts(const Json& report, const Json& documents, std::uint64_t snapshot, const Path& directory) {
    if (!documents.is_object()) throw RpcFault(-32602, "CXC import requires current document bindings");
    if (report.is_object() && report.value("format", string{}) == "cx-editor-facts/1") {
        auto result = normalize_facts(report);
        result["snapshot"] = snapshot;
        for (auto it=result["documents"].begin(); it!=result["documents"].end(); ++it)
            if (!it.value().contains("version"))
                for (auto binding=documents.begin(); binding!=documents.end(); ++binding)
                    if (document_uri_key(binding.key()) == document_uri_key(it.key()) && binding.value().contains("version"))
                        it.value()["version"] = binding.value()["version"];
        return result;
    }
    Json result = {{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"language", "cpp"},
        {"snapshot", snapshot}, {"documents", Json::object()}, {"limitations", Json::array()}, {"overloads", Json::array()}};
    if (report.is_object() && report.value("format", string{}) == "cx-compile-facts/1") {
        if (!report.contains("units") || !report["units"].is_array())
            throw RpcFault(-32602,"compile facts require an array of translation units");
        for (const auto& entry : report["units"]) {
            if (!entry.is_object() || entry.value("status",string{}) != "collected") continue;
            if (!entry.contains("sourceText") || !entry["sourceText"].is_string() ||
                !entry.contains("report") || !entry.contains("source") || !entry["source"].is_string())
                continue;
            auto working = path(entry.value("directory",string{}));
            if (!working.is_absolute()) working = directory / working;
            auto source = path(entry.value("compilerSource", entry.value("generatedSource", entry["source"].get<string>())));
            if (!source.is_absolute()) source = working / source;
            const auto uri = document_file_uri(source.lexically_normal());
            Json bound=Json::object();
            for (auto it=documents.begin(); it!=documents.end(); ++it)
                if (document_uri_key(it.key()) == uri && it.value().is_object() &&
                    it.value().contains("text") && it.value()["text"] == entry["sourceText"])
                    bound[it.key()]=it.value();
            if (entry.contains("inputMaterials") && entry.at("inputMaterials").is_array()) for (const auto& input : entry.at("inputMaterials")) {
                if (!input.is_object() || input.value("state", string{}) != "file" || !input.contains("path") || !input.at("path").is_string() || !input.contains("text")) continue;
                const auto input_uri = document_file_uri(path(input.at("path").get<string>()));
                if (entry.value("language", string{}) == "cpp2" && path(input.at("path").get<string>()).extension() == ".cpp2") continue;
                for (auto it = documents.begin(); it != documents.end(); ++it)
                    if (document_uri_key(it.key()) == input_uri && it.value().is_object() && it.value().contains("text") && it.value().at("text") == input.at("text")) bound[it.key()] = it.value();
            }
            if (bound.empty()) continue;
            Json reports = Json::array();
            const bool has_semantic = entry.contains("semantic") && entry.at("semantic").is_object() && entry.at("semantic").value("status", string{}) == "collected" && entry.at("semantic").contains("report");
            if (has_semantic) reports.push_back(entry.at("semantic").at("report"));
            if (!has_semantic || !entry.at("report").is_object() || entry.at("report").value("format", string{}) != "cxc.editor-facts.v1") reports.push_back(entry.at("report"));
            for (const auto& material : reports) {
            auto normalized=cxc_type_facts(material,bound,snapshot,working);
            for (auto it=normalized["documents"].begin(); it!=normalized["documents"].end(); ++it) {
                if (!result["documents"].contains(it.key())) {
                    result["documents"][it.key()]=it.value();
                    continue;
                }
                for (const char* field : {"types", "symbols", "nativeContexts", "diagnostics", "imports"}) if (it.value().contains(field) && it.value().at(field).is_array()) {
                    auto& rows = result["documents"][it.key()][field]; if (!rows.is_array()) rows = Json::array();
                    for (const auto& row : it.value().at(field)) if (std::find(rows.begin(), rows.end(), row) == rows.end()) rows.push_back(row);
                }
            }
            for (const auto& item : normalized.value("limitations", Json::array())) result["limitations"].push_back(item);
            }
        }
        result["limitations"].push_back(limitation("compile_facts_snapshot",
            "Native compile materials retain per-translation-unit semantic identity and advisory LowIR facts for explicitly matching source bindings."));
        return result;
    }
    const bool explicit_lint = report.is_object() && report.value("format", string{}) == "cx-lint-typed-facts/1";
    if (explicit_lint || (report.is_object() && report.value("factsSchema",string{})=="cxc.lowir-facts.v1")) {
        if (explicit_lint) result["provider"] = "cxlint-explicit-facts";
        for (auto binding=documents.begin(); binding!=documents.end(); ++binding) {
            if (!binding.value().is_object() || !binding.value().contains("version") ||
                !binding.value().contains("text") || !binding.value()["text"].is_string()) continue;
            const auto uri=document_uri_key(binding.key());
            if (!uri.starts_with("file:")) continue;
            const auto path=document_file_path(uri);
            const auto& text=binding.value()["text"].get_ref<const string&>();
            std::vector<string> errors;
            const auto findings = explicit_lint ? lint::import_typed_facts(text, u8(path), report, errors)
                : lint::import_cxc_lowir_facts(text,u8(path),report,errors,directory);
            if (!errors.empty()) throw RpcFault(-32602,errors.front());
            if (findings.empty()) continue;
            auto& document=result["documents"][uri];
            document={{"version",binding.value()["version"]},{"sourceText",text},{"language","cpp"},{"types",Json::array()},
                {"symbols",Json::array()},{"imports",Json::array()},{"diagnostics",Json::array()}};
            for (const auto& finding:findings) {
                auto diagnostic=editor_lint_diagnostic(text,finding);
                diagnostic["data"]={{"provider",explicit_lint ? "cxlint-explicit-facts" : "cxc"},
                    {"origin",explicit_lint ? "cx-lint-typed-facts/1" : "cxc.lowir-facts.v1"},
                    {"advisory",true},{"rangeMeaning",explicit_lint ? "explicit-byte-range" : "compiler-source-point"}};
                document["diagnostics"].push_back(std::move(diagnostic));
            }
        }
        result["limitations"].push_back(explicit_lint
            ? limitation("explicit_lint_facts", "Lifetime and typed rules use only explicit source-bound facts supplied by the provider; no move, ownership or lifetime evidence is inferred from tokens.")
            : limitation("lowir_advisory","LowIR initialization and pointer-origin facts are advisory observations; available diagnostics depend on the supplied native report."));
        return result;
    }
    if (report.is_object() && report.value("format", string{}) == "cxc.editor-facts.v1") {
        if (report.value("columnUnit", string{}) != "byte" || !report.contains("types") || !report["types"].is_array() ||
            !report.contains("observations") || !report["observations"].is_array())
            throw RpcFault(-32602, "CXC semantic report requires byte columns, type table and observation array");
        std::map<string, Json> types;
        for (const auto& type : report["types"]) {
            if (!type.is_object() || !type.contains("id") || !type.contains("spelling") || !type["spelling"].is_string()) continue;
            const auto key = type["id"].dump();
            if (!types.emplace(key, type).second) throw RpcFault(-32602, "CXC type ids must be unique inside one report");
        }
        std::map<string, Json> entity_table, entity_declarations;
        if (report.contains("entities") && report["entities"].is_array()) {
            for (const auto& entity : report["entities"]) {
                if (!entity.is_object() || !entity.contains("id") || !entity["id"].is_number_integer()) continue;
                entity_table.emplace(entity["id"].dump(), entity);
            }
        }
        struct EntityPoint { string uri, entity; std::size_t type_index; };
        std::vector<EntityPoint> entity_points;
        const auto import_type = [&](const Json& observation, const char* field) -> Json {
            if (!observation.contains(field) || observation[field].is_null()) return nullptr;
            const auto found = types.find(observation[field].dump());
            if (found == types.end() || found->second["spelling"].get_ref<const string&>().empty()) {
                result["limitations"].push_back(limitation("unknown_type_id", "An observation has no matching type in this report")); return nullptr;
            }
            const auto& row=found->second;
            Json converted={{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"spelling", row["spelling"]},
                {"origin", "cxc.editor-facts.v1"}, {"reportTypeId", observation[field]}, {"reportUnit", report.value("unit", Json{})},
                {"typeKind", row.value("kind", Json{})}};
            if (string(field) == "expected" && observation.contains("expectedContext")) converted["expectedContext"] = observation.at("expectedContext");
            for(const char* name:{"cppSpelling","typeKindName","cv","refQualifier","element","parameters","variadic"})
                if(row.contains(name))converted[name]=row[name];
            auto spelling=[&](const Json& id)->Json {
                auto item=types.find(id.dump());
                if(item==types.end())return nullptr;
                return item->second.value("cppSpelling",item->second.value("spelling",Json{}));
            };
            if(row.contains("element"))converted["elementSpelling"]=spelling(row["element"]);
            if(row.contains("parameters")&&row["parameters"].is_array()){
                converted["parameterSpellings"]=Json::array();
                for(const auto& id:row["parameters"])converted["parameterSpellings"].push_back(spelling(id));
            }
            return converted;
        };
        for (const auto& observation : report["observations"]) {
            if (!observation.is_object()) continue;
            auto point = observation;
            point["columnUnit"] = "byte";
            const bool has_physical = observation.value("extent", string{}) == "byte-range";
            if (has_physical) {
                if (!observation.contains("range") || !observation.at("range").is_object() || !observation.at("range").contains("file") || !observation.at("range").at("file").is_string()) {
                    result["limitations"].push_back(limitation("unknown_physical_range", "Physical compiler range has no source identity")); continue;
                }
                point["file"] = observation.at("range").at("file");
            }
            const auto uri = point_uri(point, directory);
            const Json* binding = nullptr;
            for (auto it=documents.begin(); it!=documents.end(); ++it)
                if (document_uri_key(it.key()) == uri) { binding = &it.value(); break; }
            if (!binding || !binding->contains("version") || !binding->contains("text") || !(*binding)["text"].is_string()) {
                result["limitations"].push_back(limitation("unbound_source", "Semantic source point has no explicit current document binding")); continue;
            }
            const auto& text = binding->at("text").get_ref<const string&>();
            std::optional<std::size_t> offset;
            if (has_physical) {
                const auto& range = observation.at("range");
                bool valid = range.contains("beginByte") && range.contains("endByte") && range.at("beginByte").is_number_integer() && range.at("endByte").is_number_integer();
                if (valid && ((!range.at("beginByte").is_number_unsigned() && range.at("beginByte").get<std::int64_t>() < 0) || (!range.at("endByte").is_number_unsigned() && range.at("endByte").get<std::int64_t>() < 0))) valid = false;
                if (valid) {
                    const auto begin = range.at("beginByte").get<std::uint64_t>(), end = range.at("endByte").get<std::uint64_t>();
                    if (begin < end && end <= text.size() && current_position(text, static_cast<std::size_t>(end))) offset = static_cast<std::size_t>(begin);
                }
                if (!offset) { result["limitations"].push_back(limitation("unknown_physical_range", "Physical identifier bytes do not match an exact current buffer boundary")); continue; }
            } else offset = byte_point(text, point);
            if (!offset) { result["limitations"].push_back(limitation("unknown_point", "Semantic byte location is outside the bound buffer")); continue; }
            if (*offset < text.size() && (static_cast<unsigned char>(text[*offset]) & 0xc0) == 0x80) {
                result["limitations"].push_back(limitation("unknown_point", "Semantic byte location is inside a UTF-8 character")); continue;
            }
            const auto position = current_position(text, *offset);
            if (!position) {
                result["limitations"].push_back(limitation("unknown_point", "Semantic byte location has no exact current LSP position")); continue;
            }
            Json source_range={{"start",*position},{"end",*position}};
            const char* range_meaning="compiler-source-point";
            if (observation.value("extent",string{})=="byte-range" && observation.contains("range")) {
                const auto& physical=observation.at("range");
                if (physical.is_object() && point_uri(physical,directory)==uri &&
                    physical.contains("beginByte") && physical.at("beginByte").is_number_integer() &&
                    physical.contains("endByte") && physical.at("endByte").is_number_integer() &&
                    physical.at("beginByte")>=0 && physical.at("endByte")>=0 &&
                    physical.at("beginByte").get<std::uint64_t>()==*offset &&
                    physical.at("endByte").get<std::uint64_t>()>*offset &&
                    physical.at("endByte").get<std::uint64_t>()<=text.size()) {
                    const auto end=current_position(text,physical.at("endByte").get<std::size_t>());
                    if(end) {
                        source_range["end"]=*end;
                        range_meaning="compiler-identifier-byte-range";
                    }
                }
            }
            string entity_key;
            if (observation.contains("entity") && observation["entity"].is_number_integer()) {
                const auto key=observation["entity"].dump();
                if (entity_table.contains(key)) entity_key=key;
            }
            if (!entity_key.empty() && observation.value("kind",string{})=="declaration") {
                auto& locations=entity_declarations[entity_key];
                if (locations.is_null()) locations=Json::array();
                if (locations.size()<1024) locations.push_back({{"uri",uri},{"version",binding->at("version")},{"range",source_range}});
            }
            auto computed = import_type(observation, "computed"), declared = import_type(observation, "declared"), expected = import_type(observation, "expected");
            Json constraint_context = nullptr;
            if (observation.contains("constraintContext") && observation.at("constraintContext").is_object()) {
                const auto& native = observation.at("constraintContext");
                bool supported = native.contains("parameters") && native.at("parameters").is_array() && native.at("parameters").size() <= 1024;
                for (const char* field : {"templateHeadKnown", "predicateKnown", "hasDefinition", "hasTrailing"})
                    supported = supported && native.contains(field) && native.at(field).is_boolean();
                for (const char* field : {"parameterCount", "typeConstraintCount", "normalizationState"})
                    supported = supported && native.contains(field) && native.at(field).is_number_integer();
                if (supported) {
                    constraint_context = {{"reportUnit", report.value("unit", Json{})}, {"parameters", Json::array()}, {"satisfiability", "unavailable"}};
                    for (const char* field : {"templateHeadKnown", "predicateKnown", "hasDefinition", "hasTrailing", "parameterCount", "typeConstraintCount", "normalizationState"})
                        constraint_context[field] = native.at(field);
                    if (observation.contains("entity")) constraint_context["entity"] = {{"reportEntityId", observation.at("entity")},
                        {"reportUnit", report.value("unit", Json{})}, {"identityScope", "report"}};
                    for (const auto& parameter : native.at("parameters")) {
                        if (!parameter.is_object() || !parameter.contains("position") || !parameter.at("position").is_number_integer() ||
                            !parameter.contains("depth") || !parameter.at("depth").is_number_integer() || !parameter.contains("kind") || !parameter.at("kind").is_string() ||
                            !parameter.contains("pack") || !parameter.at("pack").is_boolean() || !parameter.contains("hasValueType") || !parameter.at("hasValueType").is_boolean() ||
                            parameter.at("position") < 0 || parameter.at("depth") < 0 ||
                            (parameter.at("kind") != "template" && parameter.at("kind") != "value" && parameter.at("kind") != "type")) {
                            supported = false; break;
                        }
                        constraint_context["parameters"].push_back(parameter);
                    }
                    if (!supported) constraint_context = nullptr;
                }
                if (!supported) result["limitations"].push_back(limitation("unsupported_constraint_context", "A native template context is incomplete or unsupported"));
            }
            if (computed.is_null() && declared.is_null() && expected.is_null() && constraint_context.is_null()) continue;
            if (!result["documents"].contains(uri)) result["documents"][uri] = {
                {"version", binding->at("version")}, {"sourceText", text}, {"language", "cpp"}, {"types", Json::array()},
                {"symbols", Json::array()}, {"diagnostics", Json::array()}, {"imports", Json::array()}};
            if (!constraint_context.is_null()) result["documents"][uri]["nativeContexts"].push_back({
                {"range", source_range}, {"reportUnit", report.value("unit", Json{})},
                {"constraintContext", constraint_context}, {"rangeMeaning", range_meaning}});
            if (computed.is_null() && declared.is_null() && expected.is_null()) continue;
            const auto& display = !computed.is_null() ? computed : !declared.is_null() ? declared : expected;
            result["documents"][uri]["types"].push_back({{"range", source_range},
                {"computed", computed}, {"declared", declared}, {"expected", expected},
                {"cx", {{"provider", "cxc"}, {"spelling", display["spelling"]}, {"computed", !computed.is_null()},
                    {"origin", "cxc.editor-facts.v1"}, {"rangeMeaning", range_meaning},
                    {"observationKind", observation.value("kind", string{})}}}});
            if (!constraint_context.is_null()) result["documents"][uri]["types"].back()["cx"]["constraintContext"] = constraint_context;
            if (has_physical) result["documents"][uri]["types"].back()["cx"]["physicalRange"] = observation.at("range");
            if (observation.contains("expectedContext")) result["documents"][uri]["types"].back()["cx"]["expectedContext"] = observation.at("expectedContext");
            if (observation.contains("callContext") && observation["callContext"].is_object()) {
                const auto& call = observation["callContext"];
                if (call.contains("arityKnown") && call["arityKnown"].is_boolean() &&
                    call.contains("variadic") && call["variadic"].is_boolean() &&
                    call.contains("parameters") && call["parameters"].is_array() && call["parameters"].size() <= 1024) {
                    Json context{{"reportUnit", report.value("unit", Json{})},
                        {"arityKnown", call["arityKnown"]}, {"variadic", call["variadic"]},
                        {"returnType", import_type(call, "returnType")}, {"parameters", Json::array()}};
                    for (const auto& parameter : call["parameters"]) {
                        if (!parameter.is_object() || !parameter.contains("position") || !parameter["position"].is_number_integer() || parameter["position"] < 0)
                            continue;
                        Json item{{"position", parameter["position"]}, {"type", import_type(parameter, "type")}};
                        if (parameter.contains("name") && parameter["name"].is_string())
                            item["name"] = parameter["name"];
                        context["parameters"].push_back(std::move(item));
                    }
                    result["documents"][uri]["types"].back()["cx"]["callContext"] = std::move(context);
                }
            }
            if (!entity_key.empty()) entity_points.push_back({uri,entity_key,result["documents"][uri]["types"].size()-1});
            if (observation.contains("danglingReferenceReturn") && observation["danglingReferenceReturn"].is_object()) {
                const auto& source=observation["danglingReferenceReturn"];
                Json ownership{{"reportUnit", report.value("unit", Json{})}, {"identityScope", "report"}, {"origin", "cxc.editor-facts.v1"}};
                if (source.contains("ownerEntityId") && source.at("ownerEntityId").is_number_integer()) ownership["ownerEntityId"] = source.at("ownerEntityId");
                if (source.contains("referenceKind") && source.at("referenceKind").is_string() &&
                    (source.at("referenceKind") == "lvalue" || source.at("referenceKind") == "rvalue")) ownership["referenceKind"] = source.at("referenceKind");
                const auto reference_type = import_type(source, "referenceType");
                if (!reference_type.is_null()) ownership["referenceType"] = reference_type;
                if (source.contains("ownerLocation") && source.at("ownerLocation").is_object()) {
                    const auto& location = source.at("ownerLocation");
                    if (location.contains("file") && location.at("file").is_string() && location.contains("line") && location.at("line").is_number_integer() &&
                        location.at("line").get<std::int64_t>() > 0 && location.contains("column") && location.at("column").is_number_integer() && location.at("column").get<std::int64_t>() > 0)
                        ownership["ownerLocation"] = {{"file", location.at("file")}, {"line", location.at("line")}, {"column", location.at("column")}, {"columnUnit", "byte"}, {"base", 1}};
                }
                result["documents"][uri]["types"].back()["cx"]["ownershipContext"] = std::move(ownership);
                const string name=source.value("objectName",string{});
                const lint::LifetimeFact fact=lint::DanglingReferenceReturnFact{{*offset,0},name,
                    source.value("returnsReference",false),source.value("refersToLocalStorage",false),
                    source.value("storageDiesAtReturn",false)};
                for(const auto& finding:lint::lifetime_rule_findings(text,std::span<const lint::LifetimeFact>(&fact,1))) {
                    auto diagnostic=editor_lint_diagnostic(text,finding);
                    diagnostic["data"]={{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
                                         {"fact","dangling-reference-return"},{"rangeMeaning","compiler-source-point"}};
                    result["documents"][uri]["diagnostics"].push_back(std::move(diagnostic));
                }
            }
            if (observation.contains("localShadow") && observation["localShadow"].is_object()) {
                const auto& shadow=observation["localShadow"];
                if (shadow.contains("name") && shadow["name"].is_string() &&
                    shadow.contains("hiddenDeclaration") && shadow["hiddenDeclaration"].is_string()) {
                    const lint::TypedFact fact=lint::LocalShadowFact{{*offset,0},
                        shadow["name"].get_ref<const string&>(),shadow["hiddenDeclaration"].get_ref<const string&>(),
                        shadow.value("sameScope",false),shadow.value("distinctSemanticIdentity",false),shadow.value("nestedScope",false)};
                    for(const auto& finding:lint::typed_rule_findings(text,std::span<const lint::TypedFact>(&fact,1))) {
                        auto diagnostic=editor_lint_diagnostic(text,finding);
                        diagnostic["data"]={{"provider","cxc"},{"origin","cxc.editor-facts.v1"},{"fact","local-shadow"},{"rangeMeaning","compiler-source-point"}};
                        result["documents"][uri]["diagnostics"].push_back(std::move(diagnostic));
                    }
                }
            }
            if (!computed.is_null() && observation.contains("ignoredResult") && observation["ignoredResult"].is_object()) {
                const auto& ignored = observation["ignoredResult"];
                if (ignored.value("nonvoid", false) && ignored.value("standaloneExpressionStatement", false)) {
                    std::vector<lint::Finding> findings;
                    if (ignored.value("nodiscard", false)) {
                        const lint::NnodiscardContractFact fact{{*offset,0}, {*offset,0}, lint::ResultContract::nodiscard,
                            lint::ResultUse::discarded, true, true, true};
                        findings = lint::nodiscard_contract_findings(text, std::span<const lint::NnodiscardContractFact>(&fact,1));
                    } else {
                        const lint::TypedFact fact = lint::IgnoredResultFact{{*offset,0}, {*offset,0}, true, false, true};
                        findings = lint::typed_rule_findings(text, std::span<const lint::TypedFact>(&fact, 1));
                    }
                    for (const auto& finding : findings) {
                        auto diagnostic = editor_lint_diagnostic(text, finding);
                        diagnostic["data"] = {{"provider","cxc"}, {"origin","cxc.editor-facts.v1"}, {"fact","ignored-result"}, {"rangeMeaning","compiler-source-point"}};
                        result["documents"][uri]["diagnostics"].push_back(std::move(diagnostic));
                    }
                }
            }
            if(observation.contains("conversion") && observation["conversion"].is_object()) {
                const auto& conversion=observation["conversion"];
                const auto kind=conversion.value("kind",string{});
                if(kind!="integer-range-exclusion" && kind!="float-width-reduction" && kind!="float-to-int-domain") continue;
                const auto destination=import_type(conversion,"destination");
                if(computed.is_null() || destination.is_null()) continue;
                const lint::TypedFact fact=lint::NarrowingFact{{*offset,0},computed["spelling"].get_ref<const string&>(),
                    destination["spelling"].get_ref<const string&>(),true};
                for(const auto& finding:lint::typed_rule_findings(text,std::span<const lint::TypedFact>(&fact,1))) {
                    auto diagnostic=editor_lint_diagnostic(text,finding);
                    diagnostic["data"]={{"provider","cxc"},{"origin","cxc.editor-facts.v1"},{"conversionKind",kind},
                        {"sourceTypeId",observation["computed"]},{"destinationTypeId",conversion["destination"]},
                        {"rangeMeaning","compiler-source-point"}};
                    result["documents"][uri]["diagnostics"].push_back(std::move(diagnostic));
                }
            }
        }
        if(report.contains("inlayObservations") && report["inlayObservations"].is_array()) {
            for(const auto& item:report["inlayObservations"]) {
                if(!item.is_object() || item.value("kind",string{})!="auto" ||
                   !item.contains("file") || !item.contains("line") || !item.contains("column") ||
                   !item.contains("type") || !item["type"].is_string())continue;
                const auto uri=point_uri(item,directory);
                const Json* binding=nullptr;
                for(auto it=documents.begin();it!=documents.end();++it)
                    if(document_uri_key(it.key())==uri){binding=&it.value();break;}
                if(!binding || !binding->contains("version") || !binding->contains("text") || !binding->at("text").is_string())continue;
                const auto& text=binding->at("text").get_ref<const string&>();
                auto point=item;point["columnUnit"]="byte";
                const auto offset=byte_point(text,point);
                if(!offset)continue;
                const auto pos=current_position(text,*offset);
                if(!pos)continue;
                if(!result["documents"].contains(uri))result["documents"][uri]={
                    {"version",binding->at("version")},{"language","cpp"},{"types",Json::array()},
                    {"symbols",Json::array()},{"diagnostics",Json::array()},{"imports",Json::array()}};
                auto& rows=result["documents"][uri]["autoTypes"];
                if(rows.is_null())rows=Json::array();
                rows.push_back({{"range",{{"start",*pos},{"end",*pos}}},{"type",item["type"]}});
            }
        }
        for (const auto& point : entity_points) {
            auto& metadata=result["documents"][point.uri]["types"][point.type_index]["cx"];
            const auto& entity=entity_table.at(point.entity);
            metadata["entity"]={{"reportEntityId",entity["id"]},{"reportUnit",report.value("unit",Json{})},{"identityScope","report"}};
            if (entity.contains("name") && entity["name"].is_string()) metadata["entity"]["name"]=entity["name"];
            for(const char* field:{"storageFlags","isVariable","isFunction","constexprState","noexceptState"})
                if(entity.contains(field))metadata["entity"][field]=entity[field];
            const auto found=entity_declarations.find(point.entity);
            if (found!=entity_declarations.end()) metadata["declarations"]=found->second;
        }
        if(report.contains("noexceptThrows")&&report["noexceptThrows"].is_array())
            for(auto row:report["noexceptThrows"]){
                if(!row.is_object()||!row.value("nonthrowing",false)||!row.value("escapesBoundary",false))continue;
                row["columnUnit"]="byte";
                auto uri=point_uri(row,directory);
                const Json* bound=nullptr;
                for(auto it=documents.begin();it!=documents.end();++it)
                    if(document_uri_key(it.key())==uri){bound=&it.value();break;}
                if(!bound||!bound->contains("text")||!bound->at("text").is_string()||!bound->contains("version"))continue;
                const auto& text=bound->at("text").get_ref<const string&>();
                auto offset=byte_point(text,row);
                if(!offset||text.substr(*offset,5)!="throw")continue;
                const lint::NoexceptThrowFact fact{{*offset,5},lint::NoexceptBoundaryState::nonthrowing,
                                                  lint::ThrowEscapeState::escapes_boundary};
                auto& doc=result["documents"][uri];
                if(doc.is_null())doc={{"version",bound->at("version")},{"language","cpp"},{"types",Json::array()},
                    {"symbols",Json::array()},{"imports",Json::array()},{"diagnostics",Json::array()}};
                for(const auto& finding:lint::noexcept_rule_findings(text,std::span<const lint::NoexceptThrowFact>(&fact,1)))
                    doc["diagnostics"].push_back(editor_lint_diagnostic(text,finding));
            }
        if (report.contains("cpp2LineMaps")) project_cpp2_line_maps(result, documents, report["cpp2LineMaps"]);
        result["limitations"].push_back(limitation("point_observations", "Report-local observations supply explicit identifier ranges when available; point-only records preserve their original location. Complete rename and reference coverage remain separate."));
        return result;
    }
    Json rows;
    if (report.is_array()) rows = report;
    else if (report.is_object() && report.value("schema", string{}) == "cxc.compile.v1" && report.contains("diagnostics") && report["diagnostics"].is_array())
        rows = report["diagnostics"];
    else if (report.is_object() && (report.value("schema", string{}) == "cxc.diagnostic-facts.v1" || report.value("schema", string{}) == "cxc.overload.v1"))
        rows = Json::array({report});
    else throw RpcFault(-32602, "Expected an explicit CXC compile result, diagnostic/overload records, or normalized editor facts");
    for (auto it = documents.begin(); it != documents.end(); ++it) {
        const auto uri = document_uri_key(it.key());
        const auto& document = it.value();
        if (!document.is_object() || !document.contains("text") || !document["text"].is_string() ||
            !document.contains("version") || !document["version"].is_number_integer())
            throw RpcFault(-32602, "CXC document binding requires text and version");
        result["documents"][uri] = {{"uri", uri}, {"version", document["version"]}, {"language", document.value("languageId", string("cpp"))},
            {"types", Json::array()}, {"symbols", Json::array()}, {"diagnostics", Json::array()}, {"imports", Json::array()}};
    }
    for (const auto& row : rows) {
        if (!row.is_object()) continue;
        const auto schema = row.value("schema", string{});
        if (schema != "cxc.diagnostic-facts.v1" && schema != "cxc.overload.v1") {
            result["limitations"].push_back(limitation("unsupported_record", "A record has no supported CXC schema")); continue;
        }
        if (schema == "cxc.overload.v1" && row.value("kind", string{}) == "end") continue;
        const auto uri = point_uri(row.value("location", Json{}), directory);
        const Json* document = nullptr;
        for (auto it = documents.begin(); it != documents.end(); ++it)
            if (document_uri_key(it.key()) == uri) { document = &it.value(); break; }
        if (!document) {
            result["limitations"].push_back(limitation("unbound_source", "A compiler source location has no explicit current document binding")); continue;
        }
        const auto& text = document->at("text").get_ref<const string&>();
        if (schema == "cxc.overload.v1") {
            auto record = row;
            record["uri"] = uri; record["version"] = document->at("version");
            const auto point = byte_point(text, row["location"]);
            if (point) if (const auto position = current_position(text, *point)) record["position"] = *position;
            result["overloads"].push_back(std::move(record));
            continue;
        }
        const auto range = highlighted_range(row, text, directory, uri);
        if (!range) {
            result["limitations"].push_back(limitation("unknown_span", "A diagnostic has no exact usable byte highlight; no type range was invented")); continue;
        }
        bool found = false;
        for (const auto& fact : row.value("facts", Json::array())) {
            if (!fact.is_object() || fact.value("kind", string{}) != "conversion") continue;
            const auto actual = fact.value("actualType", string{}), expected = fact.value("expectedType", string{});
            if (actual.empty() || expected.empty()) continue;
            auto computed = native_type(actual, "diagnostic-conversion");
            auto wanted = native_type(expected, "diagnostic-conversion");
            result["documents"][uri]["types"].push_back({
                {"range", *range}, {"computed", computed}, {"expected", wanted}, {"declared", nullptr},
                {"cx", {{"provider", "cxc"}, {"spelling", actual}, {"computed", true}, {"expectedSpelling", expected},
                    {"origin", "diagnostic-conversion"}, {"rangeMeaning", "compiler-diagnostic-highlight"}}}});
            found = true;
        }
        if (!found) result["limitations"].push_back(limitation("no_type_fact", "The diagnostic has no explicit conversion type fact"));
    }
    result["limitations"].push_back(limitation("partial_type_provider", "General expression/declaration types and stable symbol identities are unavailable in CXC diagnostic/overload v1"));
    return result;
}
}

