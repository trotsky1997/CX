// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_cpp2_fact_projection.hpp"
#include "editor_current.hpp"
#include <sstream>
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
#include <set>
#include <optional>
#include <vector>

namespace cx::editor {
namespace {
// Explicit producer display points are report observations, not a project-wide
// type identity. Merge only matching current document bindings; defer point
// conflict pruning until all collected reports have been seen.
bool explicit_inlay_point(const Json& row) {
    return row.is_object() && row.contains("inlayPoint") && row.at("inlayPoint") == true &&
        row.contains("range") && row.at("range").is_object() &&
        row.at("range").contains("start") && row.at("range").contains("end") &&
        row.at("range").at("start") == row.at("range").at("end") &&
        row.contains("type") && row.at("type").is_string();
}
void merge_inlay_points(Json& target, const Json& incoming) {
    if (!target.contains("version") || !target.at("version").is_number_integer() ||
        !incoming.contains("version") || !incoming.at("version").is_number_integer() ||
        target.at("version") != incoming.at("version") ||
        !target.contains("sourceText") || !target.at("sourceText").is_string() ||
        !incoming.contains("sourceText") || incoming.at("sourceText") != target.at("sourceText") ||
        !incoming.contains("autoTypes") || !incoming.at("autoTypes").is_array()) return;
    for (const auto& row : incoming.at("autoTypes")) {
        if (!explicit_inlay_point(row)) continue;
        auto& rows = target["autoTypes"];
        if (!rows.is_array()) rows = Json::array();
        if (std::find(rows.begin(), rows.end(), row) == rows.end()) rows.push_back(row);
    }
}
// Preserve explicit partial lexical overlays across collected reports only.
// An unmarked explicit semantic array is not a partial provider report.
void merge_partial_semantics(Json& target, const Json& incoming) {
    if (!target.contains("version") || !target.at("version").is_number_integer() ||
        !incoming.contains("version") || !incoming.at("version").is_number_integer() ||
        target.at("version") != incoming.at("version") ||
        !target.contains("sourceText") || !target.at("sourceText").is_string() ||
        !incoming.contains("sourceText") || incoming.at("sourceText") != target.at("sourceText") ||
        incoming.value("semanticCoverage", string{}) != "partial" ||
        !incoming.contains("semantic") || !incoming.at("semantic").is_array()) return;
    if (target.contains("semantic") && target.value("semanticCoverage", string{}) != "partial") return;
    if (!target.contains("semantic")) target["semantic"] = Json::array();
    if (!target.at("semantic").is_array()) return;
    target["semanticCoverage"] = "partial";
    auto& tokens = target["semantic"];
    // Keep conflicting rows, not an arbitrarily chosen winner. The existing
    // partial-overlay projection suppresses ambiguity and retains local tokens.
    for (const auto& token : incoming.at("semantic"))
        if (std::find(tokens.begin(), tokens.end(), token) == tokens.end()) tokens.push_back(token);
}
void omit_conflicting_inlay_points(Json& doc) {
    if (!doc.contains("autoTypes") || !doc.at("autoTypes").is_array()) return;
    const auto& rows = doc.at("autoTypes");
    std::map<string, std::set<string>> types_at;
    for (const auto& row : rows) if (explicit_inlay_point(row))
        types_at[row.at("range").dump()].insert(row.at("type").get<string>());
    Json retained = Json::array();
    for (const auto& row : rows) {
        if (explicit_inlay_point(row) && (types_at.at(row.at("range").dump()).size() != 1 ||
            std::find(retained.begin(), retained.end(), row) != retained.end())) continue;
        retained.push_back(row);
    }
    doc["autoTypes"] = std::move(retained);
}
// A compile-material source map is a recorded frontend artifact, not an
// importer instruction to read any file. The original and generated buffers
// must both match their actual independently recorded bytes.
std::optional<string> recorded_cpp2_input(const Json& entry, const Path& expected,
                                          const char* role) {
    if (!entry.contains("inputMaterials") || !entry.at("inputMaterials").is_array()) return std::nullopt;
    std::optional<string> result;
    for (const auto& input : entry.at("inputMaterials")) {
        if (!input.is_object() || input.value("role", string{}) != role ||
            !input.contains("path") || !input.at("path").is_string()) continue;
        const auto file = path(input.at("path").get<string>());
        if (!file.is_absolute() || file.lexically_normal() != expected) continue;
        if (input.value("state", string{}) != "file" || !input.contains("text") || !input.at("text").is_string()) return std::nullopt;
        const auto& bytes = input.at("text").get_ref<const string&>();
        if (result && *result != bytes) return std::nullopt;
        result = bytes;
    }
    return result;
}
Json recorded_cpp2_projection(Json& normalized, const Json& entry, const Json& documents,
                              const Json& bound, const string& generated, const Path& directory) {
    if (entry.value("language", string{}) != "cpp2" || !directory.is_absolute() ||
        !entry.contains("sourceMap") || !entry.at("sourceMap").is_string() ||
        !entry.contains("source") || !entry.at("source").is_string()) return Json::array();
    auto absolute = [&](const string& value) {
        const auto file = path(value); return (file.is_absolute() ? file : directory / file).lexically_normal();
    };
    const auto original_file = absolute(entry.at("source").get<string>());
    const auto map_file = absolute(entry.at("sourceMap").get<string>());
    if ((original_file.extension() != ".cpp2" && original_file.extension() != ".h2") ||
        map_file.extension() != ".cxmap") return Json::array();
    const auto original = document_file_uri(original_file);
    if (original == generated) return Json::array();
    const auto* generated_binding = editor_document(bound, generated);
    const auto* original_binding = editor_document(documents, original);
    if (!generated_binding || !original_binding || !generated_binding->is_object() || !original_binding->is_object() ||
        !generated_binding->contains("text") || generated_binding->at("text") != entry.at("sourceText") ||
        !generated_binding->contains("version") || !generated_binding->at("version").is_number_integer() ||
        !original_binding->contains("version") || !original_binding->at("version").is_number_integer() ||
        !original_binding->contains("text") || !original_binding->at("text").is_string()) return Json::array();
    const auto original_bytes = recorded_cpp2_input(entry, original_file, "original-Cpp2-input");
    const auto map_bytes = recorded_cpp2_input(entry, map_file, "cpp2-source-line-map");
    if (!original_bytes || original_binding->at("text") != *original_bytes || !map_bytes ||
        map_bytes->size() > 256u * 1024u) return Json::array();
    Json lines = Json::array();
    std::istringstream file(*map_bytes);
    string row;
    while (std::getline(file, row)) {
        std::istringstream fields(row);
        unsigned long long from = 0, to = 0; string extra;
        if (!(fields >> from >> to) || (fields >> extra) || !from || !to ||
            from > 1000000 || to > 1000000 || lines.size() >= 4096) return Json::array();
        lines.push_back(Json::array({from,to}));
    }
    if (lines.empty()) return lines;
    const auto* generated_facts = editor_document(normalized.at("documents"), generated);
    if (!generated_facts || !generated_facts->contains("sourceText") ||
        generated_facts->at("sourceText") != generated_binding->at("text") ||
        !generated_facts->contains("version") || generated_facts->at("version") != generated_binding->at("version"))
        return Json::array();
    Json projection{{"documents",{{generated,*generated_facts}}}};
    Json map_bound{{generated,*generated_binding},{original,*original_binding}};
    try {
        project_cpp2_line_maps(projection, map_bound, Json::array({{
            {"generatedUri",generated},{"originalUri",original},{"lines",lines}}}));
    } catch (const RpcFault&) { return Json::array(); }
    if (!projection.contains("sourceMaps") || projection.at("sourceMaps").empty()) return Json::array();
    if (!normalized.at("documents").contains(original))
        normalized["documents"][original] = projection.at("documents").at(original);
    return projection.at("sourceMaps");
}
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
            bool primary_conflict = false;
            std::map<string, const string*> observed_bytes;
            std::set<string> observed_conflicts;
            if (entry.contains("inputMaterials") && entry.at("inputMaterials").is_array()) for (const auto& input : entry.at("inputMaterials")) {
                if (!input.is_object() || input.value("state", string{}) != "file" || !input.contains("path") || !input.at("path").is_string() || !input.contains("text")) continue;
                const auto input_uri = document_file_uri(path(input.at("path").get<string>()));
                // The primary translation source is bound by the actual
                // sourceText of this compile unit alone. An observed input
                // with the same identity may corroborate it, never replace
                // stale bytes or silently contradict the primary binding.
                if (input_uri == uri) {
                    if (input.at("text").is_string() && input.at("text") != entry.at("sourceText"))
                        primary_conflict = true;
                    continue;
                }

                const auto extension = path(input.at("path").get<string>()).extension();
                if (entry.value("language", string{}) == "cpp2" &&
                    (extension == ".cpp2" || extension == ".h2" || input.value("role", string{}) == "cpp2-source-line-map")) continue;
                if (!input.at("text").is_string()) continue;
                const auto& input_text = input.at("text").get_ref<const string&>();
                const auto [previous, added] = observed_bytes.emplace(input_uri, &input_text);
                if (!added && *previous->second != input_text)
                    observed_conflicts.insert(input_uri);
                for (auto it = documents.begin(); it != documents.end(); ++it)
                    if (document_uri_key(it.key()) == input_uri && it.value().is_object() && it.value().contains("text") && it.value().at("text") == input.at("text")) bound[it.key()] = it.value();
            }
            if (primary_conflict) {
                for (auto it=bound.begin(); it!=bound.end();) {
                    if (document_uri_key(it.key()) == uri) it=bound.erase(it);
                    else ++it;
                }
                auto conflict = limitation("compile_primary_binding_conflict",
                    "Primary sourceText and the observed physical compiler source input disagree; no primary type facts were bound for this translation unit.");
                conflict["uri"] = uri;
                result["limitations"].push_back(std::move(conflict));
            }
            // Two explicit physical input records at an identical canonical
            // URI cannot both describe this compiler invocation if their
            // bytes differ. Remove only that input, regardless of record
            // ordering or a later corroborating duplicate.
            for (const auto& input_uri : observed_conflicts) {
                for (auto it=bound.begin(); it!=bound.end();) {
                    if (document_uri_key(it.key()) == input_uri) it=bound.erase(it);
                    else ++it;
                }
                auto conflict = limitation("compile_observed_binding_conflict",
                    "Observed physical compiler input records disagree on source bytes; no facts for this input were bound for this translation unit.");
                conflict["uri"] = input_uri;
                result["limitations"].push_back(std::move(conflict));
            }
            if (bound.empty()) continue;
            // The collected nested semantic invocation owns a separate
            // sourceText. Never let the unit's current compile bytes bind a
            // stale or unbound semantic report to its primary document.
            std::vector<std::pair<const Json*, bool>> reports;
            const bool has_semantic = entry.contains("semantic") && entry.at("semantic").is_object() && entry.at("semantic").value("status", string{}) == "collected" && entry.at("semantic").contains("report");
            if (has_semantic) {
                const auto& semantic = entry.at("semantic");
                const bool recorded = semantic.contains("sourceText") && semantic.at("sourceText").is_string();
                const bool matches = recorded && semantic.at("sourceText") == entry.at("sourceText");
                if (!matches) {
                    auto issue = limitation(recorded ? "compile_semantic_binding_conflict" : "compile_semantic_binding_unavailable",
                        recorded ? "Collected semantic sourceText differs from unit sourceText; no nested semantic primary facts were bound."
                                 : "Collected semantic invocation has no recorded sourceText; no nested semantic primary facts were bound.");
                    issue["uri"] = uri;
                    result["limitations"].push_back(std::move(issue));
                }
                reports.emplace_back(&semantic.at("report"), matches);
            }
            // The top-level native editor report is the existing alias of a
            // collected semantic invocation, not a second chance to rebind it.
            // Independently collected LowIR material retains its own binding.
            if (!has_semantic || !entry.at("report").is_object() || entry.at("report").value("format", string{}) != "cxc.editor-facts.v1")
                reports.emplace_back(&entry.at("report"), true);
            for (const auto& [report_data, primary_current] : reports) {
            const auto& material = *report_data;
            auto material_bound = bound;
            if (!primary_current) {
                for (auto it=material_bound.begin(); it!=material_bound.end();) {
                    if (document_uri_key(it.key()) == uri) it=material_bound.erase(it);
                    else ++it;
                }
            }
            if (material_bound.empty()) continue;
            auto normalized=cxc_type_facts(material,material_bound,snapshot,working);
            Json recorded_maps = Json::array();
            if (material.is_object() && material.value("format", string{}) == "cxc.editor-facts.v1")
                recorded_maps = recorded_cpp2_projection(normalized,entry,documents,material_bound,uri,directory);

            for (auto it=normalized["documents"].begin(); it!=normalized["documents"].end(); ++it) {
                if (!result["documents"].contains(it.key())) {
                    result["documents"][it.key()]=it.value();
                    continue;
                }
                merge_inlay_points(result["documents"][it.key()], it.value());
                merge_partial_semantics(result["documents"][it.key()], it.value());
                for (const char* field : {"types", "symbols", "nativeContexts", "diagnostics", "imports"}) if (it.value().contains(field) && it.value().at(field).is_array()) {
                    auto& rows = result["documents"][it.key()][field]; if (!rows.is_array()) rows = Json::array();
                    for (const auto& row : it.value().at(field)) if (std::find(rows.begin(), rows.end(), row) == rows.end()) rows.push_back(row);
                }
            }
            for (const auto& map : recorded_maps) {
                const auto original = map.at("originalUri").get<string>();
                const auto* existing_original = editor_document(result.at("documents"), original);
                const auto* existing_generated = editor_document(result.at("documents"), uri);
                const auto* projected_original = editor_document(normalized.at("documents"), original);
                const auto* projected_generated = editor_document(normalized.at("documents"), uri);
                auto matches = [](const Json* a, const Json* b) {
                    return a && b && a->contains("sourceText") && b->contains("sourceText") &&
                        a->at("sourceText") == b->at("sourceText") && a->contains("version") &&
                        b->contains("version") && a->at("version") == b->at("version");
                };
                if (!matches(existing_original,projected_original) || !matches(existing_generated,projected_generated)) continue;
                auto& maps = result["sourceMaps"];
                if (maps.is_null()) maps = Json::array();
                if (std::find(maps.begin(), maps.end(), map) == maps.end()) maps.push_back(map);
            }
            for (const auto& item : normalized.value("limitations", Json::array())) result["limitations"].push_back(item);
            }
        }
        for (auto& doc : result["documents"]) omit_conflicting_inlay_points(doc);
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
        std::set<string> ambiguous_semantic_entities;
        if (report.contains("entities") && report["entities"].is_array()) {
            for (const auto& entity : report["entities"]) {
                if (!entity.is_object() || !entity.contains("id") || !entity["id"].is_number_integer()) continue;
                const auto key = entity["id"].dump();
                const auto [it, inserted] = entity_table.emplace(key, entity);
                if (!inserted && it->second != entity) ambiguous_semantic_entities.insert(key);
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
            if (row.contains("typeAttributes") && row.at("typeAttributes").is_object() &&
                row.at("typeAttributes").contains("noexceptKind") && row.at("typeAttributes").at("noexceptKind").is_string()) {
                const auto& kind = row.at("typeAttributes").at("noexceptKind");
                if (kind == "nonthrowing" || kind == "potentially-throwing" || kind == "dependent")
                    converted["typeAttributes"] = {{"noexceptKind",kind}};
            }
            if (row.value("typeKindName", string{}) == "fundamental" &&
                row.contains("typeAttributes") && row.at("typeAttributes").is_object()) {
                const auto& raw = row.at("typeAttributes");
                Json attributes = Json::object();
                // Raw enum/target values identify the reported scalar type.
                // Neither value is an ABI, layout, signedness or target-name proof.
                for (auto [field, limit] : {std::pair{"fundamentalKind",255}, std::pair{"target",15}})
                    if (raw.contains(field) && raw.at(field).is_number_integer() &&
                        raw.at(field) >= 0 && raw.at(field) <= limit) attributes[field] = raw.at(field);
                if (!attributes.empty()) converted["typeAttributes"] = std::move(attributes);
            }
            if (row.value("typeKindName", string{}) == "function" &&
                row.contains("typeAttributes") && row.at("typeAttributes").is_object()) {
                const auto& raw = row.at("typeAttributes");
                Json attributes = converted.value("typeAttributes", Json::object());
                // Function cv is an independent producer byte, not the
                // top-level cv or the reference qualifier.
                if (raw.contains("functionCv") && raw.at("functionCv").is_number_integer() &&
                    raw.at("functionCv") >= 0 && raw.at("functionCv") <= 255)
                    attributes["functionCv"] = raw.at("functionCv");
                if (raw.contains("unprototyped") && raw.at("unprototyped").is_boolean())
                    attributes["unprototyped"] = raw.at("unprototyped");
                if (raw.contains("variadic") && raw.at("variadic").is_boolean() &&
                    (!row.contains("variadic") || (row.at("variadic").is_boolean() &&
                                                  row.at("variadic") == raw.at("variadic"))))
                    attributes["variadic"] = raw.at("variadic");
                if (!attributes.empty()) converted["typeAttributes"] = std::move(attributes);
            }
            if (row.value("typeKindName", string{}) == "array" &&
                row.contains("typeAttributes") && row.at("typeAttributes").is_object()) {
                const auto& raw = row.at("typeAttributes");
                Json attributes = Json::object();
                for (const char* field : {"variablyModified","runtimeSized"})
                    if (raw.contains(field) && raw.at(field).is_boolean())
                        attributes[field] = raw.at(field);
                // Bounds are discriminated observations, not inferred from
                // the spelling, element type, or absence of a numeric bound.
                if (raw.contains("arrayBoundKind") && raw.at("arrayBoundKind").is_string()) {
                    const auto kind = raw.at("arrayBoundKind").get<string>();
                    const bool numeric = raw.contains("arrayBound") &&
                        raw.at("arrayBound").is_number_integer() && raw.at("arrayBound") >= 0;
                    if (numeric && ((kind == "known" && raw.at("arrayBound") > 0) ||
                                    (kind == "zero" && raw.at("arrayBound") == 0))) {
                        attributes["arrayBoundKind"] = kind;
                        attributes["arrayBound"] = raw.at("arrayBound");
                    } else if (!raw.contains("arrayBound") &&
                               (kind == "unknown" || kind == "dependent" ||
                                kind == "runtime" || kind == "star")) {
                        attributes["arrayBoundKind"] = kind;
                    }
                }
                if (!attributes.empty()) converted["typeAttributes"] = std::move(attributes);
            }
            if (row.value("typeKindName", string{}) == "vector" &&
                row.contains("typeAttributes") && row.at("typeAttributes").is_object()) {
                const auto& raw = row.at("typeAttributes");
                Json attributes = Json::object();
                if (raw.contains("extendedVector") && raw.at("extendedVector").is_boolean())
                    attributes["extendedVector"] = raw.at("extendedVector");
                if (raw.contains("vectorBoundKind") && raw.at("vectorBoundKind").is_string()) {
                    const auto kind = raw.at("vectorBoundKind").get<string>();
                    if (kind == "known" && raw.contains("vectorBound") &&
                        raw.at("vectorBound").is_number_integer() && raw.at("vectorBound") > 0) {
                        attributes["vectorBoundKind"] = kind;
                        attributes["vectorBound"] = raw.at("vectorBound");
                    } else if ((kind == "unknown" || kind == "dependent") &&
                               !raw.contains("vectorBound")) {
                        attributes["vectorBoundKind"] = kind;
                    }
                }
                if (!attributes.empty()) converted["typeAttributes"] = std::move(attributes);
            }
            // Native member-pointer owner is distinct from its element.
            // CXC report IDs start at one; zero is not a type identity.
            if (row.value("typeKindName", string{}) == "member-pointer" &&
                row.contains("owner") && row.at("owner").is_number_integer() && row.at("owner") > 0) {
                const auto found_owner = types.find(row.at("owner").dump());
                if (found_owner != types.end() && found_owner->second.at("spelling").is_string() &&
                    !found_owner->second.at("spelling").get_ref<const string&>().empty()) {
                    const auto& native_owner = found_owner->second;
                    converted["owner"] = row.at("owner");
                    converted["ownerSpelling"] = native_owner.contains("cppSpelling") &&
                        native_owner.at("cppSpelling").is_string() &&
                        !native_owner.at("cppSpelling").get_ref<const string&>().empty() ?
                        native_owner.at("cppSpelling") : native_owner.at("spelling");
                }
            }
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
            // Distinct explicit producer fields are retained separately.
            // A missing declaration boolean is never synthesized from the
            // reported entity state or function type attribute.
            if (observation.value("kind", string{}) == "declaration" &&
                !declared.is_null() && declared.value("typeKindName", string{}) == "function" &&
                !entity_key.empty() && !ambiguous_semantic_entities.contains(entity_key) &&
                entity_table.at(entity_key).value("isFunction", Json{}) == true &&
                report.contains("unit") && report.at("unit").is_string() &&
                !report.at("unit").get_ref<const string&>().empty()) {
                Json context = {{"origin","cxc.editor-facts.v1"},{"reportUnit",report.at("unit")},
                    {"reportEntityId",observation.at("entity")},{"reportTypeId",observation.at("declared")},
                    {"provenance",Json::object()}};
                if (observation.contains("declaredNoexcept") && observation.at("declaredNoexcept").is_boolean()) {
                    context["declaredNoexcept"] = observation.at("declaredNoexcept");
                    context["provenance"]["declaredNoexcept"] = "observations[].declaredNoexcept";
                }
                const auto& entity = entity_table.at(entity_key);
                if (entity.contains("noexceptState") && entity.at("noexceptState").is_number_integer()) {
                    context["entityNoexceptState"] = entity.at("noexceptState");
                    context["provenance"]["entityNoexceptState"] = "entities[].noexceptState";
                }
                if (declared.contains("typeAttributes") && declared.at("typeAttributes").contains("noexceptKind")) {
                    context["typeNoexceptKind"] = declared.at("typeAttributes").at("noexceptKind");
                    context["provenance"]["typeNoexceptKind"] = "types[].typeAttributes.noexceptKind";
                }
                if (!context.at("provenance").empty()) result["documents"][uri]["types"].back()["cx"]["exceptionContext"] = std::move(context);
            }
            if (observation.value("kind", string{}) == "declaration" &&
                !declared.is_null() && !entity_key.empty() && !ambiguous_semantic_entities.contains(entity_key) &&
                observation.at("entity").is_number_integer() && observation.at("declared").is_number_integer() &&
                report.contains("unit") && report.at("unit").is_string() &&
                !report.at("unit").get_ref<const string&>().empty()) {
                const auto& entity = entity_table.at(entity_key);
                Json context = {{"origin","cxc.editor-facts.v1"},{"reportUnit",report.at("unit")},
                    {"reportEntityId",observation.at("entity")},{"reportTypeId",observation.at("declared")},
                    {"provenance",Json::object()}};
                for (auto [field, limit] : {std::pair{"storageFlags",255}, std::pair{"constexprState",2}}) {
                    if (!entity.contains(field) || !entity.at(field).is_number_integer() ||
                        entity.at(field) < 0 || entity.at(field) > limit) continue;
                    context[field] = entity.at(field);
                    context["provenance"][field] = string("entities[].")+field;
                }
                // Category alone is not declaration-specifier evidence.
                if (!context.at("provenance").empty()) {
                    for (const char* field : {"isVariable","isFunction"})
                        if (entity.contains(field) && entity.at(field).is_boolean()) {
                            context[field] = entity.at(field);
                            context["provenance"][field] = string("entities[].")+field;
                        }
                    result["documents"][uri]["types"].back()["cx"]["declarationContext"] = std::move(context);
                }
            }
            if (observation.contains("callContext") && observation["callContext"].is_object()) {
                const auto& call = observation["callContext"];
                if (call.contains("arityKnown") && call["arityKnown"].is_boolean() &&
                    call.contains("variadic") && call["variadic"].is_boolean() &&
                    call.contains("parameters") && call["parameters"].is_array() && call["parameters"].size() <= 1024) {
                    Json context{{"reportUnit", report.value("unit", Json{})},
                        {"arityKnown", call["arityKnown"]}, {"variadic", call["variadic"]},
                        {"returnType", import_type(call, "returnType")}, {"parameters", Json::array()}};
                    for (const auto& parameter : call["parameters"]) {
                        if (!parameter.is_object() || !parameter.contains("position") || !parameter["position"].is_number_integer() || parameter["position"] < 0) {
                            // A dropped positional row cannot make a shorter
                            // array into a complete observed arity.
                            context["arityKnown"] = false;
                            continue;
                        }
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
                // Keep the original classified source/destination relation on
                // this exact observation, separately from advisory diagnostics
                // and without manufacturing a contextual expected type.
                const auto unit = report.value("unit", Json{});
                if (unit.is_string() && !unit.get_ref<const string&>().empty()) {
                    result["documents"][uri]["types"].back()["cx"]["conversion"] = {
                        {"kind",kind},{"origin","cxc.editor-facts.v1"},{"reportUnit",unit},
                        {"sourceTypeId",observation.at("computed")},{"destinationTypeId",conversion.at("destination")},
                        {"sourceType",computed},{"destinationType",destination}};
                }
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
        // Scope lookup is a dedicated producer point observation, not a
        // declaration/type extent and not a stable symbol identity.
        if (report.contains("scopeLookups") && report.at("scopeLookups").is_object() &&
            report.contains("unit") && report.at("unit").is_string() &&
            !report.at("unit").get_ref<const string&>().empty()) {
            const auto& stage = report.at("scopeLookups");
            if (stage.value("status",Json{}) == "computed" &&
                stage.contains("rows") && stage.at("rows").is_array()) {
                for (const auto& item : stage.at("rows")) {
                    if (!item.is_object() || item.value("extent",Json{}) != "point" ||
                        item.contains("range") || !item.contains("name") || !item.at("name").is_string() ||
                        item.at("name").get_ref<const string&>().empty() ||
                        !item.contains("state") || !item.at("state").is_string() ||
                        item.at("state").get_ref<const string&>().empty()) continue;
                    bool valid = true;
                    for (const char* field : {"scopeId","resolvedScopeId","matchCount","unsupportedFlags"})
                        if (!item.contains(field) || !item.at(field).is_number_integer() ||
                            item.at(field) < 0) valid = false;
                    if (!valid) continue;
                    const auto uri = point_uri(item,directory);
                    const auto* binding = editor_document(documents,uri);
                    if (!binding || !binding->contains("version") || !binding->contains("text") ||
                        !binding->at("text").is_string()) continue;
                    const auto& text = binding->at("text").get_ref<const string&>();
                    auto physical = item; physical["columnUnit"] = "byte";
                    const auto offset = byte_point(text,physical);
                    if (!offset) continue;
                    const auto position = current_position(text,*offset);
                    if (!position) continue;
                    if (!result["documents"].contains(uri)) result["documents"][uri] = {
                        {"version",binding->at("version")},{"sourceText",text},{"language","cpp"},
                        {"types",Json::array()},{"symbols",Json::array()},
                        {"diagnostics",Json::array()},{"imports",Json::array()}};
                    Json context{{"origin","cxc.editor-facts.v1"},{"reportUnit",report.at("unit")},
                        {"status",stage.at("status")},{"sourceUri",uri},{"sourceVersion",binding->at("version")},{"record",item}};
                    for (const char* field : {"requested","device"})
                        if (stage.contains(field) && stage.at(field).is_string()) context[field] = stage.at(field);
                    result["documents"][uri]["nativeContexts"].push_back({
                        {"range",{{"start",*position},{"end",*position}}},
                        {"rangeMeaning","compiler-source-point"},{"reportUnit",report.at("unit")},
                        {"scopeLookupContext",std::move(context)}});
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
                    {"version",binding->at("version")},{"sourceText",text},{"language","cpp"},{"types",Json::array()},
                    {"symbols",Json::array()},{"diagnostics",Json::array()},{"imports",Json::array()}};
                result["documents"][uri]["sourceText"] = text;
                auto& rows=result["documents"][uri]["autoTypes"];
                if(rows.is_null())rows=Json::array();
                // A dedicated producer inlay location is a display point,
                // not an identifier extent or a general type occurrence.
                rows.push_back({{"range",{{"start",*pos},{"end",*pos}}},{"type",item["type"]},{"inlayPoint",true}});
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

            // Semantic highlighting is partial evidence only. Require the
            // producer's explicit identifier extent, entity category and
            // matching source spelling; never turn a point into a range.
            if (ambiguous_semantic_entities.contains(point.entity) ||
                metadata.value("rangeMeaning", string{}) != "compiler-identifier-byte-range" ||
                !entity.contains("name") || !entity.at("name").is_string() ||
                entity.at("name").get_ref<const string&>().empty() ||
                !entity.contains("isVariable") || !entity.at("isVariable").is_boolean() ||
                !entity.contains("isFunction") || !entity.at("isFunction").is_boolean()) continue;
            const bool variable = entity.at("isVariable").get<bool>();
            const bool function = entity.at("isFunction").get<bool>();
            const auto kind = metadata.value("observationKind", string{});
            if (variable == function || (kind != "declaration" && kind != "expression")) continue;
            auto& doc = result["documents"][point.uri];
            const auto& row = doc["types"][point.type_index];
            const auto& range = row.at("range");
            const auto& text = doc.at("sourceText").get_ref<const string&>();
            const auto& physical = metadata.at("physicalRange");
            const auto begin = physical.at("beginByte").get<std::size_t>();
            const auto end = physical.at("endByte").get<std::size_t>();
            if (begin >= end || text.substr(begin, end - begin) != entity.at("name").get_ref<const string&>()) continue;
            doc["semanticCoverage"] = "partial";
            auto& semantics = doc["semantic"];
            if (semantics.is_null()) semantics = Json::array();
            semantics.push_back({{"range", range}, {"type", function ? 4 : 5},
                                 {"modifiers", kind == "declaration" ? 1 : 0}});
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

