// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "editor_cxtsp.hpp"
#include "editor_current.hpp"
#include "editor_analyzer.hpp"
#include "editor_tsp_python_type_records.hpp"
#include "editor_tsp_python_modules.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::string_view kProtocolVersion = "0.4.1";
constexpr std::string_view kFactsFormat = "cx-editor-facts/1";
constexpr std::size_t kMaxUriBytes = 16384;
constexpr std::size_t kMaxIdentifierBytes = 4096;
constexpr std::size_t kMaxNameParts = 256;
constexpr std::uint64_t kMaxLeadingDots = 256;
constexpr int kMaxArgDepth = 8;

constexpr int kErrMethodNotFound = -32601;
constexpr int kErrInvalidParams = -32602;
constexpr int kErrServerCancelled = -32802;

struct RangePos {
    std::uint64_t line = 0;
    std::uint64_t character = 0;
    bool operator==(const RangePos&) const = default;
};

struct TextRange {
    RangePos start;
    RangePos end;
    bool operator==(const TextRange&) const = default;
};

struct NodeTarget {
    string uri;
    TextRange range;
};

string ascii_lower(std::string_view sv) {
    string out;
    out.reserve(sv.size());
    for (unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::optional<unsigned char> hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return static_cast<unsigned char>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<unsigned char>(c - 'a' + 10);
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<unsigned char>(c - 'A' + 10);
    }
    return std::nullopt;
}

string normalize_uri(std::string_view uri) {
    if (uri.size() < 7 || ascii_lower(uri.substr(0, 7)) != "file://") {
        return string(uri);
    }
    string decoded;
    decoded.reserve(uri.size());
    decoded.append("file://");
    std::string_view rest = uri.substr(7);
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == '%' && i + 2 < rest.size()) {
            const auto hi = hex_digit(rest[i + 1]);
            const auto lo = hex_digit(rest[i + 2]);
            if (hi && lo) {
                const unsigned char ch = static_cast<unsigned char>((*hi << 4) | *lo);
                if (ch >= 0x20u && ch < 0x7fu) {
                    decoded.push_back(ch == '\\' ? '/' : static_cast<char>(ch));
                    i += 2;
                    continue;
                }
            }
        }
        decoded.push_back(rest[i] == '\\' ? '/' : rest[i]);
    }

    std::string_view after_scheme(decoded.data() + 7, decoded.size() - 7);
    if (after_scheme.size() >= 10 && ascii_lower(after_scheme.substr(0, 10)) == "localhost/") {
        decoded.erase(7, 9);
        after_scheme = std::string_view(decoded.data() + 7, decoded.size() - 7);
    }
    if (after_scheme.size() >= 2 && std::isalpha(static_cast<unsigned char>(after_scheme[0])) &&
        after_scheme[1] == ':') {
        decoded.insert(7, 1, '/');
        after_scheme = std::string_view(decoded.data() + 7, decoded.size() - 7);
    }
    if (after_scheme.size() >= 3 && after_scheme[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(after_scheme[1])) && after_scheme[2] == ':') {
        decoded[8] = static_cast<char>(std::tolower(static_cast<unsigned char>(decoded[8])));
    }
    while (decoded.size() > 8 && decoded.back() == '/') {
        if (decoded.size() == 11 && decoded[7] == '/' &&
            std::isalpha(static_cast<unsigned char>(decoded[8])) && decoded[9] == ':' &&
            decoded[10] == '/') {
            break;
        }
        decoded.pop_back();
    }
    return decoded;
}

const Json* find_uri_entry(const Json& map_obj, std::string_view uri) {
    if (!map_obj.is_object()) {
        return nullptr;
    }
    if (const auto it = map_obj.find(string(uri)); it != map_obj.end()) {
        return &(*it);
    }
    const string target = normalize_uri(uri);
    for (auto it = map_obj.begin(); it != map_obj.end(); ++it) {
        if (normalize_uri(it.key()) == target) {
            return &it.value();
        }
    }
    return nullptr;
}

std::uint64_t parse_nonnegative_u64(const Json& v, std::string_view field) {
    if (v.is_boolean() || !v.is_number_integer()) {
        throw RpcFault(kErrInvalidParams,
                       "Expected nonnegative integer for '" + string(field) + "'");
    }
    if (v.is_number_unsigned()) {
        return v.get<std::uint64_t>();
    }
    const auto signed_val = v.get<std::int64_t>();
    if (signed_val < 0) {
        throw RpcFault(kErrInvalidParams,
                       "Expected nonnegative integer for '" + string(field) + "'");
    }
    return static_cast<std::uint64_t>(signed_val);
}

std::optional<std::uint64_t> try_parse_nonnegative_u64(const Json& v) {
    if (v.is_boolean() || !v.is_number_integer()) {
        return std::nullopt;
    }
    if (v.is_number_unsigned()) {
        return v.get<std::uint64_t>();
    }
    const auto signed_val = v.get<std::int64_t>();
    if (signed_val < 0) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(signed_val);
}

string validate_bounded_string(const Json& v, std::string_view field,
                               std::size_t max_bytes, bool allow_empty = false) {
    if (!v.is_string()) {
        throw RpcFault(kErrInvalidParams, "Expected string for '" + string(field) + "'");
    }
    const string& s = v.get_ref<const string&>();
    if (!allow_empty && s.empty()) {
        throw RpcFault(kErrInvalidParams,
                       "Expected non-empty string for '" + string(field) + "'");
    }
    if (s.size() > max_bytes) {
        throw RpcFault(kErrInvalidParams,
                       "String exceeds size bound for '" + string(field) + "'");
    }
    for (unsigned char ch : s) {
        if (ch < 0x20u || ch == 0x7fu) {
            throw RpcFault(kErrInvalidParams,
                           "Control character in '" + string(field) + "'");
        }
    }
    return s;
}

void validate_empty_or_null_params(const Json& params) {
    if (params.is_null()) {
        return;
    }
    if (params.is_object() && params.empty()) {
        return;
    }
    throw RpcFault(kErrInvalidParams, "Expected empty or null params");
}

const Json& require_object_params(const Json& params) {
    if (!params.is_object()) {
        throw RpcFault(kErrInvalidParams, "Expected JSON object params");
    }
    return params;
}

[[noreturn]] void throw_stale_snapshot(const Session& session,
                                       std::optional<std::uint64_t> requested,
                                       const string& reason,
                                       Json extra = Json::object()) {
    Json data = std::move(extra);
    data["snapshot"] = session.snapshot;
    data["currentSnapshot"] = session.snapshot;
    if (requested.has_value()) {
        data["requestedSnapshot"] = *requested;
    }
    throw RpcFault(kErrServerCancelled, reason, std::move(data));
}

std::uint64_t require_matching_snapshot(const Session& session, const Json& params) {
    if (!params.contains("snapshot")) {
        throw RpcFault(kErrInvalidParams, "Missing required 'snapshot' parameter");
    }
    const std::uint64_t requested = parse_nonnegative_u64(params.at("snapshot"), "snapshot");
    if (requested != session.snapshot) {
        throw_stale_snapshot(session, requested, "TSP snapshot is stale");
    }
    return requested;
}

void check_optional_snapshot(const Session& session, const Json& params) {
    if (params.contains("snapshot") && !params.at("snapshot").is_null()) {
        const std::uint64_t requested = parse_nonnegative_u64(params.at("snapshot"), "snapshot");
        if (requested != session.snapshot) {
            throw_stale_snapshot(session, requested, "TSP snapshot is stale");
        }
    }
}

void check_facts_integrity(const Session& session, std::optional<std::string_view> uri) {
    if (session.facts.is_null() || (session.facts.is_object() && session.facts.empty())) {
        return;
    }
    if (!session.facts.is_object()) {
        throw_stale_snapshot(session, std::nullopt, "Invalid editor facts container");
    }
    if (session.facts.contains("format") && !session.facts.at("format").is_null()) {
        const auto& fmt = session.facts.at("format");
        if (!fmt.is_string() || fmt.get_ref<const string&>() != kFactsFormat) {
            throw_stale_snapshot(session, std::nullopt, "Unsupported or mismatched facts format");
        }
    }
    if (session.facts.contains("snapshot") && !session.facts.at("snapshot").is_null()) {
        const auto facts_snap = try_parse_nonnegative_u64(session.facts.at("snapshot"));
        if (!facts_snap.has_value()) {
            throw_stale_snapshot(session, std::nullopt, "Invalid facts snapshot");
        }
        if (*facts_snap != session.snapshot) {
            throw_stale_snapshot(session, std::nullopt,
                                 "Facts snapshot does not match current session snapshot",
                                 Json{{"factsSnapshot", *facts_snap}});
        }
    }

    if (!uri.has_value()) {
        return;
    }

    const Json* session_doc = find_uri_entry(session.documents, *uri);
    const Json* facts_doc = session.facts.contains("documents")
        ? find_uri_entry(session.facts.at("documents"), *uri)
        : nullptr;

    if (facts_doc != nullptr && facts_doc->is_object() &&
        facts_doc->contains("snapshot") && !facts_doc->at("snapshot").is_null()) {
        const auto doc_snap = try_parse_nonnegative_u64(facts_doc->at("snapshot"));
        if (!doc_snap.has_value()) {
            throw_stale_snapshot(session, std::nullopt, "Document facts snapshot is invalid",
                                 Json{{"uri", string(*uri)}});
        }
        if (*doc_snap != session.snapshot) {
            throw_stale_snapshot(session, std::nullopt,
                                 "Document facts snapshot does not match current session snapshot",
                                 Json{{"uri", string(*uri)}, {"factsSnapshot", *doc_snap}});
        }
    }

    if (session_doc != nullptr && session_doc->is_object()) {
        const bool current_binding = facts_doc && facts_doc->contains("sourceText") && session_doc->contains("text") &&
            facts_doc->at("sourceText") == session_doc->at("text") && facts_doc->contains("version") &&
            session_doc->contains("version") && facts_doc->at("version") == session_doc->at("version");
        if (facts_doc && facts_doc->contains("pythonTypeRecords") && !current_binding)
            throw_stale_snapshot(session, std::nullopt, "Python records do not match the exact current document buffer", Json{{"uri", string(*uri)}});
        if (session_doc->value("edited", false) && !current_binding) {
            throw_stale_snapshot(session, std::nullopt,
                                 "Document has been edited since facts were generated",
                                 Json{{"uri", string(*uri)}});
        }
        if (facts_doc != nullptr && facts_doc->is_object() &&
            session_doc->contains("version") && session_doc->at("version").is_number_integer() &&
            !session_doc->at("version").is_boolean() &&
            facts_doc->contains("version") && facts_doc->at("version").is_number_integer() &&
            !facts_doc->at("version").is_boolean()) {
            const auto s_ver = session_doc->at("version").get<std::int64_t>();
            const auto f_ver = facts_doc->at("version").get<std::int64_t>();
            if (s_ver != f_ver) {
                throw_stale_snapshot(session, std::nullopt,
                                     "Document version does not match facts version",
                                     Json{{"uri", string(*uri)},
                                          {"documentVersion", s_ver},
                                          {"factsVersion", f_ver}});
            }
        }
    }
}

string resolve_language(const Session& session, std::optional<std::string_view> uri) {
    if (uri.has_value()) {
        if (session.facts.is_object() && session.facts.contains("documents")) {
            if (const Json* fdoc = find_uri_entry(session.facts.at("documents"), *uri);
                fdoc != nullptr && fdoc->is_object() &&
                fdoc->contains("language") && fdoc->at("language").is_string()) {
                const string& lang = fdoc->at("language").get_ref<const string&>();
                if (!lang.empty()) {
                    return ascii_lower(lang);
                }
            }
        }
        if (const Json* sdoc = find_uri_entry(session.documents, *uri);
            sdoc != nullptr && sdoc->is_object() &&
            sdoc->contains("languageId") && sdoc->at("languageId").is_string()) {
            const string& lang = sdoc->at("languageId").get_ref<const string&>();
            if (!lang.empty()) {
                return ascii_lower(lang);
            }
        }
    }
    if (session.facts.is_object() && session.facts.contains("language") &&
        session.facts.at("language").is_string()) {
        const string& lang = session.facts.at("language").get_ref<const string&>();
        if (!lang.empty()) {
            return ascii_lower(lang);
        }
    }
    return {};
}

bool is_cpp_family(std::string_view lang) {
    return lang == "cpp" || lang == "cpp2" || lang == "c++" || lang == "c";
}

TextRange parse_range(const Json& r) {
    if (!r.is_object() || !r.contains("start") || !r.contains("end")) {
        throw RpcFault(kErrInvalidParams, "Expected range with 'start' and 'end'");
    }
    const auto& s = r.at("start");
    const auto& e = r.at("end");
    if (!s.is_object() || !e.is_object() || !s.contains("line") || !s.contains("character") ||
        !e.contains("line") || !e.contains("character")) {
        throw RpcFault(kErrInvalidParams, "Expected position with 'line' and 'character'");
    }
    TextRange out;
    out.start.line = parse_nonnegative_u64(s.at("line"), "start.line");
    out.start.character = parse_nonnegative_u64(s.at("character"), "start.character");
    out.end.line = parse_nonnegative_u64(e.at("line"), "end.line");
    out.end.character = parse_nonnegative_u64(e.at("character"), "end.character");
    if (out.end.line < out.start.line ||
        (out.end.line == out.start.line && out.end.character < out.start.character)) {
        throw RpcFault(kErrInvalidParams, "Range end precedes range start");
    }
    return out;
}

std::optional<TextRange> try_parse_range(const Json& r) {
    if (!r.is_object() || !r.contains("start") || !r.contains("end")) {
        return std::nullopt;
    }
    const auto& s = r.at("start");
    const auto& e = r.at("end");
    if (!s.is_object() || !e.is_object() || !s.contains("line") || !s.contains("character") ||
        !e.contains("line") || !e.contains("character")) {
        return std::nullopt;
    }
    const auto sl = try_parse_nonnegative_u64(s.at("line"));
    const auto sc = try_parse_nonnegative_u64(s.at("character"));
    const auto el = try_parse_nonnegative_u64(e.at("line"));
    const auto ec = try_parse_nonnegative_u64(e.at("character"));
    if (!sl || !sc || !el || !ec) {
        return std::nullopt;
    }
    return TextRange{{*sl, *sc}, {*el, *ec}};
}

NodeTarget extract_arg_target(const Json& arg, int depth,
                                std::optional<string> inherited_uri) {
    if (depth > kMaxArgDepth) {
        throw RpcFault(kErrInvalidParams, "TSP arg nesting depth exceeds limit");
    }
    if (!arg.is_object()) {
        throw RpcFault(kErrInvalidParams, "Expected object for TSP Node/Declaration");
    }

    std::optional<string> local_uri = std::move(inherited_uri);
    if (arg.contains("uri") && !arg.at("uri").is_null()) {
        local_uri = validate_bounded_string(arg.at("uri"), "uri", kMaxUriBytes);
    }

    if (arg.contains("range") && !arg.at("range").is_null() && local_uri.has_value()) {
        return NodeTarget{*local_uri, parse_range(arg.at("range"))};
    }

    if (arg.contains("node") && !arg.at("node").is_null()) {
        return extract_arg_target(arg.at("node"), depth + 1, std::move(local_uri));
    }

    if (arg.contains("declaration") && !arg.at("declaration").is_null()) {
        return extract_arg_target(arg.at("declaration"), depth + 1, std::move(local_uri));
    }

    throw RpcFault(kErrInvalidParams, "TSP arg missing valid uri and range");
}

string parse_module_descriptor(const Json& md) {
    if (!md.is_object() || !md.contains("nameParts") || !md.at("nameParts").is_array()) {
        throw RpcFault(kErrInvalidParams,
                       "Expected 'moduleDescriptor' object with 'nameParts' array");
    }
    std::uint64_t leading_dots = 0;
    if (md.contains("leadingDots") && !md.at("leadingDots").is_null()) {
        leading_dots = parse_nonnegative_u64(md.at("leadingDots"), "moduleDescriptor.leadingDots");
        if (leading_dots > kMaxLeadingDots) {
            throw RpcFault(kErrInvalidParams, "moduleDescriptor.leadingDots exceeds limit");
        }
    }
    const auto& parts = md.at("nameParts");
    if (parts.size() > kMaxNameParts) {
        throw RpcFault(kErrInvalidParams, "moduleDescriptor.nameParts exceeds limit");
    }
    if (leading_dots == 0 && parts.empty()) {
        throw RpcFault(kErrInvalidParams, "Empty moduleDescriptor");
    }
    string out(static_cast<std::size_t>(leading_dots), '.');
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const string part =
            validate_bounded_string(parts[i], "moduleDescriptor.nameParts[]", kMaxIdentifierBytes);
        if (i > 0) {
            out.push_back('.');
        }
        out.append(part);
    }
    return out;
}

Json handle_get_python_search_paths(const Session& session, const Json& raw_params) {
    const Json& params = require_object_params(raw_params);
    check_optional_snapshot(session, params);
    if (!params.contains("fromUri")) {
        throw RpcFault(kErrInvalidParams, "Missing required 'fromUri' parameter");
    }
    const string from_uri = validate_bounded_string(params.at("fromUri"), "fromUri", kMaxUriBytes);
    check_facts_integrity(session, from_uri);

    const string lang = resolve_language(session, from_uri);
    if (is_cpp_family(lang)) {
        throw RpcFault(kErrMethodNotFound,
                       "Official Python TSP operation 'typeServer/getPythonSearchPaths' is unsupported for language '" +
                           lang + "'",
                       Json{{"language", lang}, {"unsupported", true}});
    }

    if (!session.facts.is_object() || !session.facts.contains("pythonSearchPaths")) {
        return python_local_search_paths(session, from_uri);
    }
    const Json* paths = find_uri_entry(session.facts.at("pythonSearchPaths"), from_uri);
    if (paths == nullptr || paths->is_null()) {
        return python_local_search_paths(session, from_uri);
    }
    if (!paths->is_array()) {
        return nullptr;
    }
    return *paths;
}

Json handle_resolve_import(const Session& session, const Json& raw_params) {
    const Json& params = require_object_params(raw_params);
    require_matching_snapshot(session, params);
    if (!params.contains("sourceUri")) {
        throw RpcFault(kErrInvalidParams, "Missing required 'sourceUri' parameter");
    }
    if (!params.contains("moduleDescriptor")) {
        throw RpcFault(kErrInvalidParams, "Missing required 'moduleDescriptor' parameter");
    }
    const string source_uri =
        validate_bounded_string(params.at("sourceUri"), "sourceUri", kMaxUriBytes);
    const string module_name = parse_module_descriptor(params.at("moduleDescriptor"));
    check_facts_integrity(session, source_uri);

    const string lang = resolve_language(session, source_uri);
    if (is_cpp_family(lang)) {
        throw RpcFault(kErrMethodNotFound,
                       "Official Python TSP operation 'typeServer/resolveImport' is unsupported for language '" +
                           lang + "'",
                       Json{{"language", lang}, {"unsupported", true}});
    }

    if (session.facts.contains("imports")) {
        const Json* src_imports = find_uri_entry(session.facts.at("imports"), source_uri);
        if (src_imports != nullptr && src_imports->is_object()) {
            if (const auto it = src_imports->find(module_name); it != src_imports->end()) {
                if (it->is_string()) {
                    return *it;
                }
                return nullptr;
            }
        }
    }
    if (session.facts.contains("documents")) {
        const Json* doc = find_uri_entry(session.facts.at("documents"), source_uri);
        if (doc != nullptr && doc->is_object() && doc->contains("imports") &&
            doc->at("imports").is_array()) {
            for (const auto& entry : doc->at("imports")) {
                if (!entry.is_object()) {
                    continue;
                }
                bool matched = false;
                if (entry.contains("moduleName") && entry.at("moduleName").is_string() &&
                    entry.at("moduleName").get_ref<const string&>() == module_name) {
                    matched = true;
                } else if (entry.contains("name") && entry.at("name").is_string() &&
                           entry.at("name").get_ref<const string&>() == module_name) {
                    matched = true;
                } else if (entry.contains("moduleDescriptor") &&
                           entry.at("moduleDescriptor").is_object()) {
                    try {
                        matched = parse_module_descriptor(entry.at("moduleDescriptor")) ==
                                  module_name;
                    } catch (const RpcFault&) {
                        matched = false;
                    }
                }
                if (matched) {
                    for (const char* key : {"resolvedUri", "resolvedURI", "uri"}) {
                        if (entry.contains(key) && entry.at(key).is_string()) {
                            return entry.at(key);
                        }
                    }
                }
            }
        }
    }
    return resolve_python_local_import(session, source_uri, params.at("moduleDescriptor"));
}

Json handle_type_query(const Session& session, const string& method, const Json& raw_params,
                       std::string_view type_field) {
    const Json& params = require_object_params(raw_params);
    require_matching_snapshot(session, params);

    const Json* arg_ptr = nullptr;
    if (params.contains("arg") && !params.at("arg").is_null()) {
        arg_ptr = &params.at("arg");
    } else if (method == "typeServer/getExpectedType" && params.contains("node") &&
               !params.at("node").is_null()) {
        arg_ptr = &params.at("node");
    } else {
        throw RpcFault(kErrInvalidParams, "Missing required 'arg' parameter");
    }

    const NodeTarget target = extract_arg_target(*arg_ptr, 0, std::nullopt);
    check_facts_integrity(session, target.uri);

    const string lang = resolve_language(session, target.uri);
    if (session.native_tsp && lang != "cpp" && lang != "cpp2" && lang != "c++") throw RpcFault(kErrInvalidParams, "CXTSP type queries require C++ or Cpp2 native facts");
    if (session.native_tsp) {
        const auto* current = current_editor_provider_document(session, target.uri);
        const auto* open = editor_document(session.documents, target.uri);
        if (!current || !open || !current->contains("sourceText") || current->at("sourceText") != open->at("text") ||
            !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot) return nullptr;
        const auto& text = open->at("text").get_ref<const string&>();
        const Json begin{{"line", target.range.start.line}, {"character", target.range.start.character}};
        const Json end{{"line", target.range.end.line}, {"character", target.range.end.character}};
        if (offset_position(text, position_offset(text, begin)) != begin || offset_position(text, position_offset(text, end)) != end)
            throw RpcFault(kErrInvalidParams, "CXTSP range must address an exact UTF-16 boundary in the current buffer");
    }

    if (!session.facts.is_object() || !session.facts.contains("documents")) {
        return nullptr;
    }
    const Json* doc = find_uri_entry(session.facts.at("documents"), target.uri);
    if (doc == nullptr || !doc->is_object() || !doc->contains("types") ||
        !doc->at("types").is_array()) {
        return nullptr;
    }

    const string key(type_field);
    if (is_cpp_family(lang)) {
        const Json range{{"start", {{"line", target.range.start.line}, {"character", target.range.start.character}}},
            {"end", {{"line", target.range.end.line}, {"character", target.range.end.character}}}};
        if (auto analyzed = editor_analyzer_type(session, target.uri, range, key)) return *analyzed;
    }
    Json selected_native = nullptr;
    for (const auto& entry : doc->at("types")) {
        if (!entry.is_object() || !entry.contains("range")) {
            continue;
        }
        const auto entry_range = try_parse_range(entry.at("range"));
        if (!entry_range.has_value()) continue;
        if (*entry_range != target.range) {
            const auto before=[](const RangePos& a,const RangePos& b) {
                return a.line<b.line || (a.line==b.line && a.character<b.character);
            };
            const bool native_identifier=is_cpp_family(lang) && entry.contains("cx") && entry.at("cx").is_object() &&
                entry.at("cx").value("rangeMeaning",string{})=="compiler-identifier-byte-range";
            const bool point_inside=target.range.start==target.range.end &&
                !before(target.range.start,entry_range->start) && before(target.range.start,entry_range->end);
            if (!native_identifier || !point_inside) continue;
        }
        if (entry.contains(key) && !entry.at(key).is_null()) {
            // C++ reports use an explicit native extension. They never become
            // fabricated Python class/module objects in the TSP type model.
            if (is_cpp_family(lang) && (!entry.at(key).is_object() ||
                entry.at(key).value("kind", string{}) != "cx.native-type/1")) return nullptr;
            if (!is_cpp_family(lang)) return python_type_record_response(session, target.uri, *doc, entry.at(key));
            const auto& value = entry.at(key);
            if (params.contains("reportUnit") && (!value.contains("reportUnit") || value.at("reportUnit") != params.at("reportUnit"))) continue;
            if (!selected_native.is_null() && selected_native != value) throw RpcFault(kErrServerCancelled, "Native type point has conflicting current observations; select its actual project/translation-unit context");
            selected_native = value;
        }
    }
    return selected_native;
}

} // namespace

Json tsp_request(Session& session, const string& method, const Json& params) {
    if (method == "typeServer/getSupportedProtocolVersion") {
        validate_empty_or_null_params(params);
        return string(kProtocolVersion);
    }
    if (method == "typeServer/getSnapshot") {
        validate_empty_or_null_params(params);
        return session.snapshot;
    }
    if (method == "typeServer/getPythonSearchPaths") {
        if (session.native_tsp) throw RpcFault(kErrMethodNotFound, "Python search paths require the explicit Python compatibility provider");
        return handle_get_python_search_paths(session, params);
    }
    if (method == "typeServer/resolveImport") {
        if (session.native_tsp) throw RpcFault(kErrMethodNotFound, "Python import resolution requires the explicit Python compatibility provider");
        return handle_resolve_import(session, params);
    }
    if (method == "typeServer/getComputedType") {
        auto result = handle_type_query(session, method, params, "computed");
        if (result.is_null() && session.native_tsp) if (auto mapped = cxtsp_mapped_type(session, params, "computed")) return *mapped;
        return result;
    }
    if (method == "typeServer/getDeclaredType") {
        auto result = handle_type_query(session, method, params, "declared");
        if (result.is_null() && session.native_tsp) if (auto mapped = cxtsp_mapped_type(session, params, "declared")) return *mapped;
        return result;
    }
    if (method == "typeServer/getExpectedType") {
        auto result = handle_type_query(session, method, params, "expected");
        if (result.is_null() && session.native_tsp) if (auto mapped = cxtsp_mapped_type(session, params, "expected")) return *mapped;
        return result;
    }
    throw RpcFault(kErrMethodNotFound, "Unsupported TSP method: " + method);
}

} // namespace cx::editor
