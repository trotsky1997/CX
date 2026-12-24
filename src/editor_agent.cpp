// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "editor_type_occurrences.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include "editor_native_constraint_query.hpp"
#include "editor_native_module_facts.hpp"
#include "editor_analyzer.hpp"
#include "editor_project_refresh.hpp"
#include "editor_native_type_graph.hpp"
#include "editor_native_type_uses.hpp"
#include "editor_native_callable_signature.hpp"
#include "editor_native_type_decomposition.hpp"
#include "editor_analyzer_workspace_diagnostics.hpp"
#include "editor_native_type_alias_chain.hpp"
#include "editor_native_overload_set.hpp"
#include "editor_native_conversion_query.hpp"
#include "editor_msvc_report_context.hpp"
#include "editor_cpp2_type_occurrences.hpp"
#include "editor_lint_fix_action.hpp"
#include "editor_module_dependency_context.hpp"
#include "editor_cpp2_reverse_map.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t kDefaultLimit = 100;
constexpr std::size_t kMaxLimit = 500;

enum class MatchMode {
    Prefix,
    Exact,
};

struct Position {
    std::int64_t line = 0;
    std::int64_t character = 0;
};

struct Range {
    Position start;
    Position end;
};

bool operator==(const Position& a, const Position& b) {
    return a.line == b.line && a.character == b.character;
}

bool operator<=(const Position& a, const Position& b) {
    return a.line < b.line || (a.line == b.line && a.character <= b.character);
}

bool operator==(const Range& a, const Range& b) {
    return a.start == b.start && a.end == b.end;
}

bool contains_position(const Range& range, const Position& pos) {
    return range.start <= pos && pos <= range.end;
}

bool contains_range(const Range& outer, const Range& inner) {
    return outer.start <= inner.start && inner.end <= outer.end;
}

bool is_narrower_range(const Range& candidate, const Range& best) {
    if (contains_range(best, candidate) && !(candidate == best)) {
        return true;
    }
    if (contains_range(candidate, best) && !(candidate == best)) {
        return false;
    }
    const std::int64_t cand_lines = candidate.end.line - candidate.start.line;
    const std::int64_t best_lines = best.end.line - best.start.line;
    if (cand_lines != best_lines) {
        return cand_lines < best_lines;
    }
    if (cand_lines == 0) {
        const std::int64_t cand_chars = candidate.end.character - candidate.start.character;
        const std::int64_t best_chars = best.end.character - best.start.character;
        return cand_chars < best_chars;
    }
    return false;
}

const Json& require_object_params(const Json& params, Json& empty_storage) {
    if (params.is_null()) {
        empty_storage = Json::object();
        return empty_storage;
    }
    if (!params.is_object()) {
        throw RpcFault(-32602, "Invalid params: expected object");
    }
    return params;
}

std::optional<std::uint64_t> parse_non_negative_u64(const Json& value, std::string_view field_name) {
    if (value.is_null()) {
        return std::nullopt;
    }
    if (value.is_boolean() || (!value.is_number_integer() && !value.is_number_unsigned())) {
        throw RpcFault(-32602, string("Invalid params: ") + string(field_name) + " must be a non-negative integer");
    }
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
    }
    const auto signed_val = value.get<std::int64_t>();
    if (signed_val < 0) {
        throw RpcFault(-32602, string("Invalid params: ") + string(field_name) + " must be non-negative");
    }
    return static_cast<std::uint64_t>(signed_val);
}

std::optional<std::int64_t> parse_i64(const Json& value, std::string_view field_name) {
    if (value.is_null()) {
        return std::nullopt;
    }
    if (value.is_boolean() || (!value.is_number_integer() && !value.is_number_unsigned())) {
        throw RpcFault(-32602, string("Invalid params: ") + string(field_name) + " must be an integer");
    }
    if (value.is_number_unsigned()) {
        const auto unsigned_val = value.get<std::uint64_t>();
        if (unsigned_val > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            throw RpcFault(-32602, string("Invalid params: ") + string(field_name) + " is out of range");
        }
        return static_cast<std::int64_t>(unsigned_val);
    }
    return value.get<std::int64_t>();
}

std::optional<string> parse_optional_string(const Json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return std::nullopt;
    }
    if (!it->is_string()) {
        throw RpcFault(-32602, string("Invalid params: ") + key + " must be a string");
    }
    return it->get<string>();
}

bool parse_optional_bool(const Json& obj, const char* key, bool default_value) {
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return default_value;
    }
    if (!it->is_boolean()) {
        throw RpcFault(-32602, string("Invalid params: ") + key + " must be a boolean");
    }
    return it->get<bool>();
}

void validate_snapshot_if_present(const Session& session, const Json& params) {
    const auto it = params.find("snapshot");
    if (it == params.end() || it->is_null()) {
        return;
    }
    const auto requested = parse_non_negative_u64(*it, "snapshot");
    if (requested.has_value() && *requested != session.snapshot) {
        throw RpcFault(
            -32802,
            "Snapshot is stale",
            Json{{"requested", *requested}, {"current", session.snapshot}}
        );
    }
}

std::pair<std::size_t, std::size_t> parse_pagination(const Json& params) {
    std::size_t offset = 0;
    std::size_t limit = kDefaultLimit;
    if (const auto it = params.find("offset"); it != params.end() && !it->is_null()) {
        const auto parsed = parse_non_negative_u64(*it, "offset");
        if (parsed.has_value()) {
            offset = static_cast<std::size_t>(std::min<std::uint64_t>(*parsed, std::numeric_limits<std::size_t>::max()));
        }
    }
    if (const auto it = params.find("limit"); it != params.end() && !it->is_null()) {
        const auto parsed = parse_non_negative_u64(*it, "limit");
        if (parsed.has_value()) {
            limit = static_cast<std::size_t>(std::min<std::uint64_t>(*parsed, kMaxLimit));
        }
    }
    return {offset, limit};
}

MatchMode parse_match_mode(const Json& params) {
    if (const auto it = params.find("regex"); it != params.end() && !it->is_null()) {
        throw RpcFault(
            -32602,
            "Regex filtering is not supported; use exact or prefix matchMode",
            Json{{"supportedMatchModes", Json::array({"exact", "prefix"})}}
        );
    }
    const auto mode = parse_optional_string(params, "matchMode");
    if (!mode.has_value() || *mode == "prefix") {
        return MatchMode::Prefix;
    }
    if (*mode == "exact") {
        return MatchMode::Exact;
    }
    throw RpcFault(
        -32602,
        "Unsupported matchMode: " + *mode,
        Json{{"supportedMatchModes", Json::array({"exact", "prefix"})}}
    );
}

char ascii_lower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool matches_text(std::string_view candidate, std::string_view query, MatchMode mode, bool case_sensitive) {
    if (mode == MatchMode::Exact) {
        if (candidate.size() != query.size()) {
            return false;
        }
    } else {
        if (candidate.size() < query.size()) {
            return false;
        }
    }
    const std::size_t len = (mode == MatchMode::Exact) ? candidate.size() : query.size();
    if (case_sensitive) {
        return candidate.substr(0, len) == query;
    }
    for (std::size_t i = 0; i < len; ++i) {
        if (ascii_lower(candidate[i]) != ascii_lower(query[i])) {
            return false;
        }
    }
    return true;
}

Position parse_position(const Json& json_pos, std::string_view label) {
    if (!json_pos.is_object()) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " must be an object");
    }
    const auto line_it = json_pos.find("line");
    const auto char_it = json_pos.find("character");
    if (line_it == json_pos.end() || char_it == json_pos.end()) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " requires line and character");
    }
    const auto line = parse_non_negative_u64(*line_it, "line");
    const auto character = parse_non_negative_u64(*char_it, "character");
    if (!line.has_value() || !character.has_value()
        || *line > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())
        || *character > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " coordinates are out of range");
    }
    return Position{static_cast<std::int64_t>(*line), static_cast<std::int64_t>(*character)};
}

Range parse_range(const Json& json_range, std::string_view label) {
    if (!json_range.is_object()) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " must be an object");
    }
    const auto start_it = json_range.find("start");
    const auto end_it = json_range.find("end");
    if (start_it == json_range.end() || end_it == json_range.end()) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " requires start and end");
    }
    Range r{
        parse_position(*start_it, "range.start"),
        parse_position(*end_it, "range.end")
    };
    if (!(r.start <= r.end)) {
        throw RpcFault(-32602, string("Invalid params: ") + string(label) + " start must not follow end");
    }
    return r;
}

std::optional<Range> try_parse_facts_range(const Json& json_range) {
    if (!json_range.is_object()) {
        return std::nullopt;
    }
    const auto start_it = json_range.find("start");
    const auto end_it = json_range.find("end");
    if (start_it == json_range.end() || end_it == json_range.end()
        || !start_it->is_object() || !end_it->is_object()) {
        return std::nullopt;
    }
    const auto parse_coord = [](const Json& pos, Position& out) -> bool {
        const auto l_it = pos.find("line");
        const auto c_it = pos.find("character");
        if (l_it == pos.end() || c_it == pos.end()
            || l_it->is_boolean() || c_it->is_boolean()
            || (!l_it->is_number_integer() && !l_it->is_number_unsigned())
            || (!c_it->is_number_integer() && !c_it->is_number_unsigned())) {
            return false;
        }
        const auto to_i64 = [](const Json& v, std::int64_t& dst) -> bool {
            if (v.is_number_unsigned()) {
                const auto u = v.get<std::uint64_t>();
                if (u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    return false;
                }
                dst = static_cast<std::int64_t>(u);
                return true;
            }
            dst = v.get<std::int64_t>();
            return dst >= 0;
        };
        return to_i64(*l_it, out.line) && to_i64(*c_it, out.character);
    };
    Range r;
    if (!parse_coord(*start_it, r.start) || !parse_coord(*end_it, r.end)) {
        return std::nullopt;
    }
    if (!(r.start <= r.end)) {
        return std::nullopt;
    }
    return r;
}

Json build_provenance(const Session& session) {
    Json format_val = nullptr;
    Json provider_val = nullptr;
    Json language_val = nullptr;
    if (session.facts.is_object()) {
        if (const auto it = session.facts.find("format"); it != session.facts.end() && it->is_string()) {
            format_val = *it;
        }
        if (const auto it = session.facts.find("provider"); it != session.facts.end() && it->is_string()) {
            provider_val = *it;
        }
        if (const auto it = session.facts.find("language"); it != session.facts.end() && it->is_string()) {
            language_val = *it;
        }
    }
    return Json{
        {"format", std::move(format_val)},
        {"provider", std::move(provider_val)},
        {"language", std::move(language_val)},
        {"snapshot", session.snapshot}
    };
}

const Json* find_facts_documents(const Session& session) {
    if (!session.facts.is_object()) {
        return nullptr;
    }
    const auto it = session.facts.find("documents");
    if (it == session.facts.end() || !it->is_object()) {
        return nullptr;
    }
    return &(*it);
}

const Json* find_open_document(const Session& session, const string& uri) {
    if (!session.documents.is_object()) {
        return nullptr;
    }
    const auto it = session.documents.find(uri);
    if (it == session.documents.end() || !it->is_object()) {
        return nullptr;
    }
    return &(*it);
}

struct DocumentProvenance {
    Json version = nullptr;
    Json document_version = nullptr;
    Json facts_version = nullptr;
    Json language = nullptr;
};

DocumentProvenance resolve_document_provenance(const Session& session, const string& uri, const Json* facts_doc) {
    DocumentProvenance info;
    const Json* open_doc = find_open_document(session, uri);
    if (open_doc != nullptr) {
        if (const auto it = open_doc->find("version"); it != open_doc->end() && (it->is_number_integer() || it->is_number_unsigned()) && !it->is_boolean()) {
            info.document_version = *it;
        }
        if (const auto it = open_doc->find("languageId"); it != open_doc->end() && it->is_string()) {
            info.language = *it;
        }
    }
    if (facts_doc != nullptr && facts_doc->is_object()) {
        if (const auto it = facts_doc->find("version"); it != facts_doc->end() && (it->is_number_integer() || it->is_number_unsigned()) && !it->is_boolean()) {
            info.facts_version = *it;
        }
        if (const auto it = facts_doc->find("language"); it != facts_doc->end() && it->is_string()) {
            info.language = *it;
        }
    }
    if (info.language.is_null() && session.facts.is_object()) {
        if (const auto it = session.facts.find("language"); it != session.facts.end() && it->is_string()) {
            info.language = *it;
        }
    }
    info.version = !info.facts_version.is_null() ? info.facts_version : info.document_version;
    return info;
}

std::vector<std::int64_t> parse_int_or_int_array(const Json& obj, const char* key) {
    std::vector<std::int64_t> result;
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return result;
    }
    if (it->is_array()) {
        for (const auto& elem : *it) {
            const auto parsed = parse_i64(elem, key);
            if (parsed.has_value()) {
                result.push_back(*parsed);
            }
        }
        return result;
    }
    const auto parsed = parse_i64(*it, key);
    if (parsed.has_value()) {
        result.push_back(*parsed);
    }
    return result;
}

std::int64_t parse_severity_item(const Json& elem) {
    if (elem.is_string()) {
        string lowered;
        const auto raw = elem.get<string>();
        lowered.reserve(raw.size());
        for (char c : raw) {
            lowered.push_back(ascii_lower(c));
        }
        if (lowered == "error") return 1;
        if (lowered == "warning") return 2;
        if (lowered == "information" || lowered == "info") return 3;
        if (lowered == "hint") return 4;
        throw RpcFault(-32602, "Invalid params: unknown severity '" + raw + "'");
    }
    const auto val = parse_i64(elem, "severity");
    if (!val.has_value() || *val < 1 || *val > 4) {
        throw RpcFault(-32602, "Invalid params: severity must be in range 1..4");
    }
    return *val;
}

std::vector<std::int64_t> parse_severity_filter(const Json& obj) {
    std::vector<std::int64_t> result;
    const auto it = obj.find("severity");
    if (it == obj.end() || it->is_null()) {
        return result;
    }
    if (it->is_array()) {
        for (const auto& elem : *it) {
            result.push_back(parse_severity_item(elem));
        }
        return result;
    }
    result.push_back(parse_severity_item(*it));
    return result;
}

bool contains_i64(const std::vector<std::int64_t>& vec, std::int64_t value) {
    return std::find(vec.begin(), vec.end(), value) != vec.end();
}

std::size_t count_cx_types(const Json& types_array) {
    if (!types_array.is_array()) {
        return 0;
    }
    std::size_t count = 0;
    for (const auto& entry : types_array) {
        if (entry.is_object()) {
            const auto it = entry.find("cx");
            if (it != entry.end() && !it->is_null()) {
                ++count;
            }
        }
    }
    return count;
}

Json handle_capabilities(const Session& session, const Json& params) {
    (void)params;
    std::size_t open_doc_count = session.documents.is_object() ? session.documents.size() : 0;
    std::size_t facts_doc_count = 0;
    std::size_t symbol_count = 0;
    std::size_t diagnostic_count = 0;
    std::size_t type_count = 0;
    std::size_t cx_type_count = 0;
    std::size_t official_type_count = 0;

    if (const Json* docs = find_facts_documents(session)) {
        facts_doc_count = docs->size();
        for (const auto& [uri, doc] : docs->items()) {
            (void)uri;
            if (!doc.is_object()) {
                continue;
            }
            if (const auto s_it = doc.find("symbols"); s_it != doc.end() && s_it->is_array()) {
                symbol_count += s_it->size();
            }
            if (const auto d_it = doc.find("diagnostics"); d_it != doc.end() && d_it->is_array()) {
                diagnostic_count += d_it->size();
            }
            if (const auto t_it = doc.find("types"); t_it != doc.end() && t_it->is_array()) {
                type_count += t_it->size();
                cx_type_count += count_cx_types(*t_it);
                for (const auto& entry : *t_it) {
                    if (!entry.is_object()) {
                        continue;
                    }
                    const bool has_official =
                        (entry.contains("computed") && !entry["computed"].is_null())
                        || (entry.contains("declared") && !entry["declared"].is_null())
                        || (entry.contains("expected") && !entry["expected"].is_null());
                    if (has_official) {
                        ++official_type_count;
                    }
                }
            }
        }
    }

    return Json{
        {"provenance", build_provenance(session)},
        {"session", Json{
            {"initialized", session.initialized},
            {"shutdown", session.shutdown},
            {"exit", session.exit},
            {"root", session.root.empty() ? Json(nullptr) : Json(u8(session.root))},
            {"openDocumentCount", open_doc_count},
            {"factsDocumentCount", facts_doc_count}
        }},
        {"capabilities", Json{
            {"readOnly", true},
            {"mutating", false},
            {"subprocessExecution", false},
            {"methods", Json::array({
                "cx/capabilities",
                "cx/snapshot",
                "cx/symbols",
                "cx/diagnostics",
                "cx/type",
                "cx/typeSnapshot",
                "cx/nativeConstraints",
                "cx/nativeModuleFacts",
                "cx/analyze",
                "cx/analyzerQuery",
                "cx/analyzerCapabilities",
                "cx/loadProjectFacts",
                "cx/refreshProjectFacts",
                "cx/nativeTypeGraph","cx/nativeTypeUses","cx/nativeCallableSignature", "cx/nativeTypeDecomposition", "cx/nativeTypeAliasChain", "cx/nativeOverloadSet", "cx/nativeConversion", "cx/nativeToolchainContext", "cx/cpp2TypeOccurrences", "cx/analyzerWorkspaceDiagnostics",
                "cx/moduleDependencyContext",
                "cx/cpp2GeneratedLocations",
                "cx/typeOccurrences",
                "cx/configPatterns",
                "cx/debugConfiguration"
            })},
            {"symbols", Json{
                {"supported", true},
                {"matchModes", Json::array({"exact", "prefix"})},
                {"regexSupported", false},
                {"bounded", true},
                {"defaultLimit", kDefaultLimit},
                {"maxLimit", kMaxLimit},
                {"observedCount", symbol_count}
            }},
            {"diagnostics", Json{
                {"supported", true},
                {"matchModes", Json::array({"exact", "prefix"})},
                {"regexSupported", false},
                {"bounded", true},
                {"defaultLimit", kDefaultLimit},
                {"maxLimit", kMaxLimit},
                {"observedCount", diagnostic_count}
            }},
            {"type", Json{
                {"supported", true},
                {"cxTypeExtension", true},
                {"cxTypeField", "cx"},
                {"preservesFacts", true},
                {"synthesizesTypes", false},
                {"officialPythonTypeSynthesis", false},
                {"observedTypeCount", type_count},
                {"observedCxTypeCount", cx_type_count},
                {"observedOfficialTypeCount", official_type_count}
            }},
            {"configPatterns", Json{
                {"supported", true},
                {"processesSourceFiles", false},
                {"regexExecution", false}
            }},
            {"debugConfiguration", Json{
                {"supported", true},
                {"delegatesTo", "debug_configuration"}
            }}
        }}
    };
}

Json handle_snapshot(const Session& session, const Json& params) {
    const auto uri_filter = parse_optional_string(params, "uri");
    const bool include_documents = parse_optional_bool(params, "includeDocuments", true);
    const auto [offset, limit] = parse_pagination(params);

    const Json* facts_docs = find_facts_documents(session);
    std::set<string> all_uris;
    if (session.documents.is_object()) {
        for (const auto& [uri, doc] : session.documents.items()) {
            (void)doc;
            all_uris.insert(uri);
        }
    }
    if (facts_docs != nullptr) {
        for (const auto& [uri, doc] : facts_docs->items()) {
            (void)doc;
            all_uris.insert(uri);
        }
    }

    std::size_t total_symbols = 0;
    std::size_t total_diagnostics = 0;
    std::size_t total_types = 0;
    std::size_t total_cx_types = 0;

    std::vector<Json> matching_docs;
    for (const auto& uri : all_uris) {
        const Json* open_doc = find_open_document(session, uri);
        const Json* facts_doc = nullptr;
        if (facts_docs != nullptr) {
            const auto it = facts_docs->find(uri);
            if (it != facts_docs->end() && it->is_object()) {
                facts_doc = &(*it);
            }
        }
        std::size_t sym_n = 0;
        std::size_t diag_n = 0;
        std::size_t type_n = 0;
        std::size_t cx_type_n = 0;
        std::size_t import_n = 0;
        if (facts_doc != nullptr) {
            if (const auto it = facts_doc->find("symbols"); it != facts_doc->end() && it->is_array()) {
                sym_n = it->size();
            }
            if (const auto it = facts_doc->find("diagnostics"); it != facts_doc->end() && it->is_array()) {
                diag_n = it->size();
            }
            if (const auto it = facts_doc->find("types"); it != facts_doc->end() && it->is_array()) {
                type_n = it->size();
                cx_type_n = count_cx_types(*it);
            }
            if (const auto it = facts_doc->find("imports"); it != facts_doc->end() && it->is_array()) {
                import_n = it->size();
            }
        }
        total_symbols += sym_n;
        total_diagnostics += diag_n;
        total_types += type_n;
        total_cx_types += cx_type_n;

        if (uri_filter.has_value() && uri != *uri_filter) {
            continue;
        }
        if (include_documents) {
            const auto doc_prov = resolve_document_provenance(session, uri, facts_doc);
            matching_docs.push_back(Json{
                {"uri", uri},
                {"open", open_doc != nullptr},
                {"inFacts", facts_doc != nullptr},
                {"language", doc_prov.language},
                {"version", doc_prov.version},
                {"documentVersion", doc_prov.document_version},
                {"factsVersion", doc_prov.facts_version},
                {"symbolCount", sym_n},
                {"diagnosticCount", diag_n},
                {"typeCount", type_n},
                {"cxTypeCount", cx_type_n},
                {"importCount", import_n}
            });
        }
    }

    Json docs_page = Json::array();
    const std::size_t total_docs = include_documents ? matching_docs.size() : (uri_filter.has_value() ? (all_uris.contains(*uri_filter) ? 1u : 0u) : all_uris.size());
    if (include_documents && offset < matching_docs.size() && limit > 0) {
        const std::size_t end_idx = std::min(matching_docs.size(), offset + limit);
        for (std::size_t i = offset; i < end_idx; ++i) {
            docs_page.push_back(std::move(matching_docs[i]));
        }
    }

    const bool has_python_search_paths =
        session.facts.is_object() && session.facts.contains("pythonSearchPaths") && session.facts["pythonSearchPaths"].is_object() && !session.facts["pythonSearchPaths"].empty();
    const bool has_imports =
        session.facts.is_object() && session.facts.contains("imports") && session.facts["imports"].is_object() && !session.facts["imports"].empty();
    const bool has_source_maps =
        session.facts.is_object() && session.facts.contains("sourceMaps") && session.facts["sourceMaps"].is_array() && !session.facts["sourceMaps"].empty();

    const std::size_t returned = docs_page.size();
    return Json{
        {"snapshot", session.snapshot},
        {"initialized", session.initialized},
        {"shutdown", session.shutdown},
        {"exit", session.exit},
        {"root", session.root.empty() ? Json(nullptr) : Json(u8(session.root))},
        {"provenance", build_provenance(session)},
        {"counts", Json{
            {"openDocuments", session.documents.is_object() ? session.documents.size() : 0},
            {"factsDocuments", facts_docs != nullptr ? facts_docs->size() : 0},
            {"symbols", total_symbols},
            {"diagnostics", total_diagnostics},
            {"types", total_types},
            {"cxTypes", total_cx_types}
        }},
        {"hasPythonSearchPaths", has_python_search_paths},
        {"hasImports", has_imports},
        {"hasSourceMaps", has_source_maps},
        {"documents", std::move(docs_page)},
        {"total", total_docs},
        {"returned", returned},
        {"offset", offset},
        {"limit", limit},
        {"truncated", include_documents ? (offset + returned < total_docs) : false}
    };
}

Json handle_symbols(const Session& session, const Json& params) {
    validate_snapshot_if_present(session, params);
    const auto uri_filter = parse_optional_string(params, "uri");
    const auto uri_prefix = parse_optional_string(params, "uriPrefix");
    const auto query = parse_optional_string(params, "query");
    const MatchMode match_mode = parse_match_mode(params);
    const bool case_sensitive = parse_optional_bool(params, "caseSensitive", true);
    const bool include_details = parse_optional_bool(params, "includeDetails", false);
    const auto kinds = parse_int_or_int_array(params, "kind");
    const auto [offset, limit] = parse_pagination(params);

    std::size_t total = 0;
    Json items = Json::array();

    if (const Json* facts_docs = find_facts_documents(session)) {
        for (const auto& [uri, doc] : facts_docs->items()) {
            if (uri_filter.has_value() && uri != *uri_filter) {
                continue;
            }
            if (uri_prefix.has_value() && !matches_text(uri, *uri_prefix, MatchMode::Prefix, true)) {
                continue;
            }
            if (!doc.is_object()) {
                continue;
            }
            const auto sym_it = doc.find("symbols");
            if (sym_it == doc.end() || !sym_it->is_array()) {
                continue;
            }
            const auto doc_prov = resolve_document_provenance(session, uri, &doc);
            for (const auto& sym : *sym_it) {
                if (!sym.is_object()) {
                    continue;
                }
                const auto name_it = sym.find("name");
                const string name = (name_it != sym.end() && name_it->is_string()) ? name_it->get<string>() : string{};
                if (query.has_value() && !matches_text(name, *query, match_mode, case_sensitive)) {
                    continue;
                }
                if (!kinds.empty()) {
                    const auto kind_it = sym.find("kind");
                    if (kind_it == sym.end() || kind_it->is_boolean() || (!kind_it->is_number_integer() && !kind_it->is_number_unsigned())) {
                        continue;
                    }
                    const auto kind_val = parse_i64(*kind_it, "symbol.kind");
                    if (!kind_val.has_value() || !contains_i64(kinds, *kind_val)) {
                        continue;
                    }
                }

                if (total >= offset && items.size() < limit) {
                    Json item = Json::object();
                    item["uri"] = uri;
                    item["version"] = doc_prov.version;
                    item["documentVersion"] = doc_prov.document_version;
                    item["factsVersion"] = doc_prov.facts_version;
                    item["language"] = doc_prov.language;
                    item["name"] = name;
                    for (const char* field : {"kind", "detail", "range", "selectionRange"}) {
                        if (const auto fit = sym.find(field); fit != sym.end()) {
                            item[field] = *fit;
                        }
                    }
                    if (include_details) {
                        for (const char* field : {"definition", "references", "hover", "completion", "signature"}) {
                            if (const auto fit = sym.find(field); fit != sym.end()) {
                                item[field] = *fit;
                            }
                        }
                    }
                    items.push_back(std::move(item));
                }
                ++total;
            }
        }
    }

    const std::size_t returned = items.size();
    return Json{
        {"provenance", build_provenance(session)},
        {"symbols", std::move(items)},
        {"total", total},
        {"returned", returned},
        {"offset", offset},
        {"limit", limit},
        {"truncated", offset + returned < total}
    };
}

Json handle_diagnostics(const Session& session, const Json& params) {
    validate_snapshot_if_present(session, params);
    const auto uri_filter = parse_optional_string(params, "uri");
    const auto uri_prefix = parse_optional_string(params, "uriPrefix");
    const auto source_filter = parse_optional_string(params, "source");
    auto query = parse_optional_string(params, "query");
    const auto msg_filter = parse_optional_string(params, "message");
    if (query.has_value() && msg_filter.has_value() && *query != *msg_filter) {
        throw RpcFault(-32602, "Invalid params: conflicting query and message filters");
    }
    if (!query.has_value() && msg_filter.has_value()) {
        query = msg_filter;
    }
    const MatchMode match_mode = parse_match_mode(params);
    const bool case_sensitive = parse_optional_bool(params, "caseSensitive", true);
    const auto severities = parse_severity_filter(params);
    const auto [offset, limit] = parse_pagination(params);

    std::optional<Json> code_filter;
    if (const auto it = params.find("code"); it != params.end() && !it->is_null()) {
        if (!it->is_string() && (it->is_boolean() || (!it->is_number_integer() && !it->is_number_unsigned()))) {
            throw RpcFault(-32602, "Invalid params: code must be a string or integer");
        }
        code_filter = *it;
    }

    std::size_t total = 0;
    Json items = Json::array();

    if (const Json* facts_docs = find_facts_documents(session)) {
        for (const auto& [uri, doc] : facts_docs->items()) {
            if (uri_filter.has_value() && uri != *uri_filter) {
                continue;
            }
            if (uri_prefix.has_value() && !matches_text(uri, *uri_prefix, MatchMode::Prefix, true)) {
                continue;
            }
            if (!doc.is_object()) {
                continue;
            }
            const auto diag_it = doc.find("diagnostics");
            if (diag_it == doc.end() || !diag_it->is_array()) {
                continue;
            }
            const auto doc_prov = resolve_document_provenance(session, uri, &doc);
            for (const auto& diag : *diag_it) {
                if (!diag.is_object()) {
                    continue;
                }
                if (!severities.empty()) {
                    const auto sev_it = diag.find("severity");
                    if (sev_it == diag.end() || sev_it->is_boolean() || (!sev_it->is_number_integer() && !sev_it->is_number_unsigned())) {
                        continue;
                    }
                    const auto sev_val = parse_i64(*sev_it, "diagnostic.severity");
                    if (!sev_val.has_value() || !contains_i64(severities, *sev_val)) {
                        continue;
                    }
                }
                if (source_filter.has_value()) {
                    const auto src_it = diag.find("source");
                    if (src_it == diag.end() || !src_it->is_string() || src_it->get<string>() != *source_filter) {
                        continue;
                    }
                }
                if (code_filter.has_value()) {
                    const auto code_it = diag.find("code");
                    if (code_it == diag.end() || *code_it != *code_filter) {
                        continue;
                    }
                }
                if (query.has_value()) {
                    const auto msg_it = diag.find("message");
                    const string msg = (msg_it != diag.end() && msg_it->is_string()) ? msg_it->get<string>() : string{};
                    if (!matches_text(msg, *query, match_mode, case_sensitive)) {
                        continue;
                    }
                }

                if (total >= offset && items.size() < limit) {
                    Json item = diag;
                    item["uri"] = uri;
                    item["version"] = doc_prov.version;
                    item["documentVersion"] = doc_prov.document_version;
                    item["factsVersion"] = doc_prov.facts_version;
                    item["language"] = doc_prov.language;
                    items.push_back(std::move(item));
                }
                ++total;
            }
        }
    }

    const std::size_t returned = items.size();
    return Json{
        {"provenance", build_provenance(session)},
        {"diagnostics", std::move(items)},
        {"total", total},
        {"returned", returned},
        {"offset", offset},
        {"limit", limit},
        {"truncated", offset + returned < total}
    };
}

string extract_type_uri(const Json& params) {
    if (const auto direct = parse_optional_string(params, "uri"); direct.has_value() && !direct->empty()) {
        return *direct;
    }
    if (const auto td_it = params.find("textDocument"); td_it != params.end() && td_it->is_object()) {
        if (const auto td_uri = parse_optional_string(*td_it, "uri"); td_uri.has_value() && !td_uri->empty()) {
            return *td_uri;
        }
    }
    if (const auto node_it = params.find("node"); node_it != params.end() && node_it->is_object()) {
        if (const auto node_uri = parse_optional_string(*node_it, "uri"); node_uri.has_value() && !node_uri->empty()) {
            return *node_uri;
        }
    }
    throw RpcFault(-32602, "Invalid params: uri is required");
}

Json handle_type(const Session& session, const Json& params) {
    validate_snapshot_if_present(session, params);
    const string uri = extract_type_uri(params);

    std::optional<Range> target_range;
    std::optional<Position> target_pos;
    if (const auto it = params.find("range"); it != params.end() && !it->is_null()) {
        target_range = parse_range(*it, "range");
    } else if (const auto node_it = params.find("node"); node_it != params.end() && node_it->is_object()) {
        if (const auto nr_it = node_it->find("range"); nr_it != node_it->end() && !nr_it->is_null()) {
            target_range = parse_range(*nr_it, "node.range");
        }
    }
    if (const auto it = params.find("position"); it != params.end() && !it->is_null()) {
        target_pos = parse_position(*it, "position");
    }
    if (!target_range.has_value() && !target_pos.has_value()) {
        throw RpcFault(-32602, "Invalid params: range or position is required");
    }

    const auto range_match_opt = parse_optional_string(params, "rangeMatch");
    string range_match = range_match_opt.value_or(target_range.has_value() ? "exact" : "narrowest");
    if (range_match != "exact" && range_match != "narrowest") {
        throw RpcFault(-32602, "Invalid params: rangeMatch must be 'exact' or 'narrowest'");
    }
    if (!target_range.has_value() && range_match == "exact") {
        throw RpcFault(-32602, "Invalid params: rangeMatch 'exact' requires a range");
    }

    const Json* facts_docs = find_facts_documents(session);
    const Json* facts_doc = nullptr;
    if (facts_docs != nullptr) {
        const auto it = facts_docs->find(uri);
        if (it != facts_docs->end() && it->is_object()) {
            facts_doc = &(*it);
        }
    }
    const auto doc_prov = resolve_document_provenance(session, uri, facts_doc);

    const Json* matched_entry = nullptr;
    std::optional<Range> matched_range;

    if (facts_doc != nullptr) {
        if (const auto t_it = facts_doc->find("types"); t_it != facts_doc->end() && t_it->is_array()) {
            for (const auto& entry : *t_it) {
                if (!entry.is_object()) {
                    continue;
                }
                const auto er_it = entry.find("range");
                if (er_it == entry.end()) {
                    continue;
                }
                const auto entry_range = try_parse_facts_range(*er_it);
                if (!entry_range.has_value()) {
                    continue;
                }
                if (range_match == "exact") {
                    if (*entry_range == *target_range) {
                        if (matched_entry == nullptr
                            || ((!matched_entry->contains("cx") || (*matched_entry)["cx"].is_null())
                                && entry.contains("cx") && !entry["cx"].is_null())) {
                            matched_entry = &entry;
                            matched_range = *entry_range;
                        }
                    }
                } else {
                    const bool encloses = target_range.has_value()
                        ? contains_range(*entry_range, *target_range)
                        : contains_position(*entry_range, *target_pos);
                    if (!encloses) {
                        continue;
                    }
                    if (matched_entry == nullptr || is_narrower_range(*entry_range, *matched_range)) {
                        matched_entry = &entry;
                        matched_range = *entry_range;
                    }
                }
            }
        }
    }

    Json cx_type = nullptr;
    Json computed = nullptr;
    Json declared = nullptr;
    Json expected = nullptr;
    Json response_range = nullptr;

    if (matched_entry != nullptr) {
        response_range = (*matched_entry)["range"];
        if (const auto it = matched_entry->find("cx"); it != matched_entry->end()) {
            cx_type = *it;
        }
        if (const auto it = matched_entry->find("computed"); it != matched_entry->end()) {
            computed = *it;
        }
        if (const auto it = matched_entry->find("declared"); it != matched_entry->end()) {
            declared = *it;
        }
        if (const auto it = matched_entry->find("expected"); it != matched_entry->end()) {
            expected = *it;
        }
    } else if (target_range.has_value()) {
        response_range = Json{
            {"start", Json{{"line", target_range->start.line}, {"character", target_range->start.character}}},
            {"end", Json{{"line", target_range->end.line}, {"character", target_range->end.character}}}
        };
    }

    const bool has_cx = !cx_type.is_null();
    const auto native = [](const Json& value) { return value.is_object() && value.value("kind", string{}) == "cx.native-type/1"; };
    const bool has_native = native(computed) || native(declared) || native(expected);
    const bool has_official = (!computed.is_null() && !native(computed)) || (!declared.is_null() && !native(declared)) || (!expected.is_null() && !native(expected));

    return Json{
        {"provenance", build_provenance(session)},
        {"uri", uri},
        {"version", doc_prov.version},
        {"documentVersion", doc_prov.document_version},
        {"factsVersion", doc_prov.facts_version},
        {"language", doc_prov.language},
        {"range", std::move(response_range)},
        {"found", matched_entry != nullptr},
        {"hasCx", has_cx},
        {"hasOfficialTypes", has_official},
        {"hasNativeTypes", has_native},
        {"cx", std::move(cx_type)},
        {"computed", std::move(computed)},
        {"declared", std::move(declared)},
        {"expected", std::move(expected)}
    };
}

Json handle_config_patterns(const Session& session, const Json& params) {
    (void)params;
    Json configured_sources = nullptr;
    Json configured_exclude = nullptr;
    if (session.configuration.is_object()) {
        if (const auto it = session.configuration.find("sources"); it != session.configuration.end()) {
            configured_sources = *it;
        }
        if (const auto it = session.configuration.find("exclude"); it != session.configuration.end()) {
            configured_exclude = *it;
        }
    }

    return Json{
        {"provenance", build_provenance(session)},
        {"processedSourceFiles", false},
        {"regexExecuted", false},
        {"schema", Json{
            {"fields", Json{
                {"sources", Json{
                    {"description", "Workspace source inclusion patterns selecting source inputs."},
                    {"acceptedForms", Json::array({
                        Json{{"kind", "literal"}, {"shape", "string | {literal: string} | {kind: 'literal', pattern: string}"}},
                        Json{{"kind", "regex"}, {"shape", "{regex: string} | {kind: 'regex', pattern: string}"}}
                    })}
                }},
                {"exclude", Json{
                    {"description", "Workspace exclusion patterns filtering matched paths."},
                    {"acceptedForms", Json::array({
                        Json{{"kind", "literal"}, {"shape", "string | {literal: string} | {kind: 'literal', pattern: string}"}},
                        Json{{"kind", "regex"}, {"shape", "{regex: string} | {kind: 'regex', pattern: string}"}}
                    })}
                }}
            }},
            {"patternKinds", Json{
                {"literal", Json{
                    {"kind", "literal"},
                    {"description", "Literal path or prefix string comparison without wildcard expansion."},
                    {"globExpansion", false},
                    {"regexMetacharacters", false}
                }},
                {"regex", Json{
                    {"kind", "regex"},
                    {"description", "Regular expression pattern hint evaluated by native config consumers, not executed by editor_agent."},
                    {"executedHere", false}
                }}
            }},
            {"byteSemantics", Json{
                {"encoding", "utf-8"},
                {"pathRepresentation", "UTF-8 byte strings via cx::u8(Path) and cx::path(string)"},
                {"separatorNormalization", "Forward-slash '/' canonical separators; Windows backslashes normalized for portable pattern comparison"},
                {"editorCoordinateNote", "Config patterns operate on UTF-8 byte strings; LSP/TSP range positions use zero-based UTF-16 code units converted via position_offset/offset_position."}
            }}
        }},
        {"configured", Json{
            {"sources", std::move(configured_sources)},
            {"exclude", std::move(configured_exclude)}
        }}
    };
}

} // namespace

Json agent_request(Session& session, const string& method, const Json& params) {
    Json empty_params;
    const Json& effective_params = require_object_params(params, empty_params);

    if (method == "cx/capabilities") {
        return handle_capabilities(session, effective_params);
    }
    if (method == "cx/snapshot") {
        return handle_snapshot(session, effective_params);
    }
    if (method == "cx/symbols") {
        return handle_symbols(session, effective_params);
    }
    if (method == "cx/diagnostics") {
        return handle_diagnostics(session, effective_params);
    }
    if (method == "cx/type") {
        return handle_type(session, effective_params);
    }
    if (method == "cx/typeSnapshot") return native_snapshot_query(session, effective_params);
    if (method == "cx/nativeConstraints") return native_context_query(session, effective_params);
    if (method == "cx/nativeModuleFacts") return native_module_query(session, effective_params);
    if (method == "cx/analyze" || method == "cx/analyzerQuery" || method == "cx/analyzerCapabilities") return editor_analyzer_request(session, method, effective_params);
    if (method == "cx/loadProjectFacts" || method == "cx/refreshProjectFacts") return project_facts_request(session, method, effective_params);
    if (method == "cx/nativeTypeGraph") return native_type_graph(session, effective_params);
    if (method == "cx/nativeTypeUses") return native_type_uses(session, effective_params);
    if (method == "cx/nativeCallableSignature") return native_callable_signature(session, effective_params);
    if (method == "cx/nativeTypeDecomposition") return native_type_decomposition(session, effective_params);
    if (method == "cx/nativeTypeAliasChain") return native_type_alias_chain(session, effective_params);
    if (method == "cx/nativeOverloadSet") return native_overload_set(session, effective_params);
    if (method == "cx/nativeConversion") return native_conversion_query(session, effective_params);
    if (method == "cx/nativeToolchainContext") return native_toolchain_context_query(effective_params);
    if (method == "cx/cpp2TypeOccurrences") return cpp2_type_occurrences(session, effective_params);
    if (method == "cx/analyzerWorkspaceDiagnostics") return analyzer_workspace_diagnostics(session);
    if (method == "cx/moduleDependencyContext") return editor_module_dependency_context(session, effective_params);
    if (method == "cx/cpp2GeneratedLocations") return cpp2_reverse_map_request(session, effective_params);
    if (method == "cx/typeOccurrences") {
        return native_type_occurrences(session, effective_params);
    }
    if (method == "cx/configPatterns") {
        return handle_config_patterns(session, effective_params);
    }
    if (method == "cx/debugConfiguration") {
        return debug_configuration(session, effective_params);
    }

    throw RpcFault(
        -32601,
        "Method not found: " + method,
        Json{{"method", method}}
    );
}

} // namespace cx::editor
