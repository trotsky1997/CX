// SPDX-License-Identifier: Apache-2.0
#include "editor_stable_declaration.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t kDefaultWorkspaceSymbolLimit = 200;
constexpr std::size_t kDefaultReferencesLimit = 200;
constexpr std::size_t kDefaultCompletionLimit = 100;
constexpr int kDefaultSymbolKind = 13; // Variable

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

bool starts_with_icase(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[i]);
        const auto b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

bool contains_icase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const auto a = static_cast<unsigned char>(haystack[i + j]);
            const auto b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

string percent_decode(std::string_view input) {
    string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi = hex_digit(input[i + 1]);
            const int lo = hex_digit(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

bool is_ascii_alpha(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

string canonical_uri_key(std::string_view uri) {
    if (starts_with_icase(uri, "file://")) {
        std::string_view rest = uri.substr(7);
        if (starts_with_icase(rest, "localhost/")) {
            rest = rest.substr(9);
        }
        string decoded = percent_decode(rest);
        for (char& ch : decoded) {
            if (ch == '\\') ch = '/';
        }
        if (decoded.size() >= 2 && is_ascii_alpha(decoded[0]) && decoded[1] == ':' &&
            (decoded.size() == 2 || decoded[2] == '/')) {
            decoded.insert(decoded.begin(), '/');
        }
        if (decoded.size() >= 3 && decoded[0] == '/' && is_ascii_alpha(decoded[1]) && decoded[2] == ':' &&
            (decoded.size() == 3 || decoded[3] == '/')) {
            decoded[1] = static_cast<char>(std::tolower(static_cast<unsigned char>(decoded[1])));
        }
        return "file://" + decoded;
    }
    return percent_decode(uri);
}

struct ObjectEntry {
    string key;
    const Json* value = nullptr;
};

std::optional<ObjectEntry> find_object_entry(const Json& map_obj, const string& uri) {
    if (!map_obj.is_object()) return std::nullopt;
    if (const auto it = map_obj.find(uri); it != map_obj.end() && it->is_object()) {
        return ObjectEntry{uri, &(*it)};
    }
    const string target = canonical_uri_key(uri);
    for (const auto& [k, v] : map_obj.items()) {
        if (v.is_object() && canonical_uri_key(k) == target) {
            return ObjectEntry{k, &v};
        }
    }
    return std::nullopt;
}

string resolve_output_uri(const Session& session, const string& uri) {
    if (const auto open_entry = find_object_entry(session.documents, uri)) {
        if (const auto it = open_entry->value->find("uri");
            it != open_entry->value->end() && it->is_string() && !it->get_ref<const string&>().empty()) {
            return it->get<string>();
        }
        return open_entry->key;
    }
    if (const auto facts_docs = session.facts.find("documents");
        facts_docs != session.facts.end() && facts_docs->is_object()) {
        if (const auto fact_entry = find_object_entry(*facts_docs, uri)) {
            return fact_entry->key;
        }
    }
    return uri;
}

std::optional<std::int64_t> read_integer_field(const Json& obj, const char* field) {
    if (!obj.is_object()) return std::nullopt;
    if (const auto it = obj.find(field); it != obj.end() && it->is_number_integer()) {
        return it->get<std::int64_t>();
    }
    return std::nullopt;
}

Json read_version_for_uri(const Session& session, const string& uri) {
    if (const auto open_entry = find_object_entry(session.documents, uri)) {
        if (const auto ver = read_integer_field(*open_entry->value, "version")) {
            return *ver;
        }
    }
    if (const auto docs_it = session.facts.find("documents");
        docs_it != session.facts.end() && docs_it->is_object()) {
        if (const auto fact_entry = find_object_entry(*docs_it, uri)) {
            if (const auto ver = read_integer_field(*fact_entry->value, "version")) {
                return *ver;
            }
        }
    }
    return nullptr;
}

bool is_valid_position(const Json& pos) {
    if (!pos.is_object()) return false;
    const auto line_it = pos.find("line");
    const auto char_it = pos.find("character");
    if (line_it == pos.end() || char_it == pos.end()) return false;
    if (!line_it->is_number_integer() || !char_it->is_number_integer()) return false;
    return line_it->get<std::int64_t>() >= 0 && char_it->get<std::int64_t>() >= 0;
}

bool is_valid_range(const Json& range) {
    if (!range.is_object()) return false;
    const auto start_it = range.find("start");
    const auto end_it = range.find("end");
    if (start_it == range.end() || end_it == range.end()) return false;
    if (!is_valid_position(*start_it) || !is_valid_position(*end_it)) return false;
    const auto s_line = (*start_it)["line"].get<std::int64_t>();
    const auto s_char = (*start_it)["character"].get<std::int64_t>();
    const auto e_line = (*end_it)["line"].get<std::int64_t>();
    const auto e_char = (*end_it)["character"].get<std::int64_t>();
    return s_line < e_line || (s_line == e_line && s_char <= e_char);
}

int compare_positions(const Json& a, const Json& b) {
    const auto al = a["line"].get<std::int64_t>();
    const auto bl = b["line"].get<std::int64_t>();
    if (al < bl) return -1;
    if (al > bl) return 1;
    const auto ac = a["character"].get<std::int64_t>();
    const auto bc = b["character"].get<std::int64_t>();
    if (ac < bc) return -1;
    if (ac > bc) return 1;
    return 0;
}

bool ranges_equal(const Json& a, const Json& b) {
    return compare_positions(a["start"], b["start"]) == 0 &&
           compare_positions(a["end"], b["end"]) == 0;
}

bool position_in_range_inclusive(const Json& pos, const Json& range) {
    return compare_positions(range["start"], pos) <= 0 &&
           compare_positions(pos, range["end"]) <= 0;
}

bool position_in_range_strict(const Json& pos, const Json& range) {
    const int cmp_start = compare_positions(range["start"], pos);
    const int cmp_end = compare_positions(pos, range["end"]);
    if (compare_positions(range["start"], range["end"]) == 0) {
        return cmp_start == 0;
    }
    return cmp_start <= 0 && cmp_end < 0;
}

bool range_contains_range(const Json& outer, const Json& inner) {
    return compare_positions(outer["start"], inner["start"]) <= 0 &&
           compare_positions(inner["end"], outer["end"]) <= 0;
}

bool range_strictly_smaller(const Json& a, const Json& b) {
    if (ranges_equal(a, b)) return false;
    if (range_contains_range(b, a)) return true;
    if (range_contains_range(a, b)) return false;
    const auto a_lines = a["end"]["line"].get<std::int64_t>() - a["start"]["line"].get<std::int64_t>();
    const auto b_lines = b["end"]["line"].get<std::int64_t>() - b["start"]["line"].get<std::int64_t>();
    if (a_lines != b_lines) return a_lines < b_lines;
    if (a_lines == 0) {
        const auto a_chars = a["end"]["character"].get<std::int64_t>() - a["start"]["character"].get<std::int64_t>();
        const auto b_chars = b["end"]["character"].get<std::int64_t>() - b["start"]["character"].get<std::int64_t>();
        return a_chars < b_chars;
    }
    const auto a_end = a["end"]["character"].get<std::int64_t>();
    const auto b_end = b["end"]["character"].get<std::int64_t>();
    return a_end < b_end;
}

bool ranges_overlap(const Json& a, const Json& b) {
    if (compare_positions(a["start"], a["end"]) == 0) {
        return position_in_range_inclusive(a["start"], b);
    }
    if (compare_positions(b["start"], b["end"]) == 0) {
        return position_in_range_inclusive(b["start"], a);
    }
    return compare_positions(a["start"], b["end"]) < 0 &&
           compare_positions(b["start"], a["end"]) < 0;
}

string extract_text_document_uri(const Json& params) {
    if (!params.is_object()) {
        throw RpcFault(-32602, "Invalid params: expected object");
    }
    const auto td_it = params.find("textDocument");
    if (td_it == params.end() || !td_it->is_object()) {
        throw RpcFault(-32602, "Invalid params: missing textDocument");
    }
    const auto uri_it = td_it->find("uri");
    if (uri_it == td_it->end() || !uri_it->is_string() || uri_it->get_ref<const string&>().empty()) {
        throw RpcFault(-32602, "Invalid params: missing textDocument.uri");
    }
    return uri_it->get<string>();
}

Json extract_position(const Json& params) {
    if (!params.is_object()) {
        throw RpcFault(-32602, "Invalid params: expected object");
    }
    const auto pos_it = params.find("position");
    if (pos_it == params.end() || !is_valid_position(*pos_it)) {
        throw RpcFault(-32602, "Invalid params: missing or invalid position");
    }
    return *pos_it;
}

Json extract_range(const Json& params) {
    if (!params.is_object()) {
        throw RpcFault(-32602, "Invalid params: expected object");
    }
    const auto range_it = params.find("range");
    if (range_it == params.end() || !is_valid_range(*range_it)) {
        throw RpcFault(-32602, "Invalid params: missing or invalid range");
    }
    return *range_it;
}

struct DocumentContext {
    string requested_uri;
    string output_uri;
    const Json* open_doc = nullptr;
    const Json* fact_doc = nullptr;
};

void ensure_target_uri_not_stale(const Session& session, const string& uri) {
    const auto open_entry = find_object_entry(session.documents, uri);
    if (!open_entry) return;
    const auto docs_it = session.facts.find("documents");
    if (docs_it == session.facts.end() || !docs_it->is_object()) return;
    const auto fact_entry = find_object_entry(*docs_it, uri);
    if (!fact_entry) return;

    const auto open_ver = read_integer_field(*open_entry->value, "version");
    const auto fact_ver = read_integer_field(*fact_entry->value, "version");
    if (open_ver && fact_ver && *open_ver != *fact_ver) {
        throw RpcFault(-32802,
                       "Stale document facts: version mismatch",
                       Json{{"uri", uri}, {"documentVersion", *open_ver}, {"factsVersion", *fact_ver}});
    }
}

DocumentContext resolve_document_context(const Session& session, const Json& params) {
    const string uri = extract_text_document_uri(params);
    const auto open_entry = find_object_entry(session.documents, uri);
    std::optional<ObjectEntry> fact_entry;
    if (const auto docs_it = session.facts.find("documents");
        docs_it != session.facts.end() && docs_it->is_object()) {
        fact_entry = find_object_entry(*docs_it, uri);
    }

    const auto req_ver = read_integer_field(params["textDocument"], "version");
    const auto open_ver = open_entry ? read_integer_field(*open_entry->value, "version") : std::nullopt;
    const auto fact_ver = fact_entry ? read_integer_field(*fact_entry->value, "version") : std::nullopt;

    if (open_ver && req_ver && *open_ver != *req_ver) {
        throw RpcFault(-32802,
                       "Stale request document version",
                       Json{{"uri", uri}, {"documentVersion", *open_ver}, {"requestVersion", *req_ver}});
    }
    if (open_ver && fact_ver && *open_ver != *fact_ver) {
        throw RpcFault(-32802,
                       "Stale document facts: version mismatch",
                       Json{{"uri", uri}, {"documentVersion", *open_ver}, {"factsVersion", *fact_ver}});
    }
    if (fact_ver && req_ver && *fact_ver != *req_ver) {
        throw RpcFault(-32802,
                       "Stale document facts for requested version",
                       Json{{"uri", uri}, {"factsVersion", *fact_ver}, {"requestVersion", *req_ver}});
    }

    DocumentContext ctx;
    ctx.requested_uri = uri;
    ctx.open_doc = open_entry ? open_entry->value : nullptr;
    ctx.fact_doc = fact_entry ? fact_entry->value : nullptr;
    ctx.output_uri = open_entry ? resolve_output_uri(session, open_entry->key)
                                : (fact_entry ? fact_entry->key : uri);
    return ctx;
}

bool is_open_document_stale(const Session& session, const string& fact_uri, const Json& fact_doc) {
    const auto open_entry = find_object_entry(session.documents, fact_uri);
    if (!open_entry) return false;
    const auto open_ver = read_integer_field(*open_entry->value, "version");
    const auto fact_ver = read_integer_field(fact_doc, "version");
    return open_ver && fact_ver && *open_ver != *fact_ver;
}

std::size_t resolve_limit(const Json& params,
                          const Session& session,
                          std::initializer_list<const char*> config_keys,
                          std::size_t default_limit) {
    if (params.is_object()) {
        if (const auto it = params.find("limit"); it != params.end() && !it->is_null()) {
            if (!it->is_number_integer()) {
                throw RpcFault(-32602, "Invalid params: limit must be an integer");
            }
            const auto val = it->get<std::int64_t>();
            if (val < 0) {
                throw RpcFault(-32602, "Invalid params: limit must be non-negative");
            }
            return static_cast<std::size_t>(val);
        }
    }
    if (session.configuration.is_object()) {
        if (const auto limits_it = session.configuration.find("limits");
            limits_it != session.configuration.end() && limits_it->is_object()) {
            for (const char* key : config_keys) {
                if (const auto v = read_integer_field(*limits_it, key); v && *v >= 0) {
                    return static_cast<std::size_t>(*v);
                }
            }
        }
        for (const char* key : config_keys) {
            if (const auto v = read_integer_field(session.configuration, key); v && *v >= 0) {
                return static_cast<std::size_t>(*v);
            }
        }
    }
    return default_limit;
}

struct SymbolCandidate {
    const Json* symbol = nullptr;
    Json outer_range;
    Json inner_range;
    bool strict_outer = false;
    bool strict_inner = false;
    bool in_inner = false;
    bool explicitly_preferred = false;
};

bool is_explicitly_preferred(const Json& sym) {
    for (const char* flag : {"selected", "primary", "active", "preferred"}) {
        if (const auto it = sym.find(flag); it != sym.end() && it->is_boolean() && it->get<bool>()) {
            return true;
        }
    }
    return false;
}

void collect_symbol_candidates(const Json& symbols,
                               const Json& pos,
                               std::vector<SymbolCandidate>& out) {
    if (!symbols.is_array()) return;
    for (const auto& sym : symbols) {
        if (!sym.is_object()) continue;
        const bool has_range = sym.contains("range") && is_valid_range(sym["range"]);
        const bool has_sel = sym.contains("selectionRange") && is_valid_range(sym["selectionRange"]);
        if (has_range || has_sel) {
            const Json& outer = has_range ? sym["range"] : sym["selectionRange"];
            const Json& inner = has_sel ? sym["selectionRange"] : outer;
            const bool inc_outer = position_in_range_inclusive(pos, outer);
            const bool inc_inner = position_in_range_inclusive(pos, inner);
            if (inc_outer || inc_inner) {
                SymbolCandidate cand;
                cand.symbol = &sym;
                cand.outer_range = outer;
                cand.inner_range = inner;
                cand.strict_outer = position_in_range_strict(pos, outer);
                cand.strict_inner = position_in_range_strict(pos, inner);
                cand.in_inner = inc_inner;
                cand.explicitly_preferred = is_explicitly_preferred(sym);
                out.push_back(std::move(cand));
            }
        }
        if (const auto children_it = sym.find("children");
            children_it != sym.end() && children_it->is_array()) {
            collect_symbol_candidates(*children_it, pos, out);
        }
    }
}

bool candidate_ranks_better(const SymbolCandidate& a, const SymbolCandidate& b) {
    if (a.strict_outer != b.strict_outer) return a.strict_outer;
    if (!ranges_equal(a.outer_range, b.outer_range)) {
        return range_strictly_smaller(a.outer_range, b.outer_range);
    }
    if (a.in_inner != b.in_inner) return a.in_inner;
    if (a.strict_inner != b.strict_inner) return a.strict_inner;
    if (!ranges_equal(a.inner_range, b.inner_range)) {
        return range_strictly_smaller(a.inner_range, b.inner_range);
    }
    return false;
}

std::vector<SymbolCandidate> select_smallest_candidates(const Json& fact_doc, const Json& pos) {
    std::vector<SymbolCandidate> all;
    if (const auto it = fact_doc.find("symbols"); it != fact_doc.end()) {
        collect_symbol_candidates(*it, pos, all);
    }
    if (all.empty()) return {};

    std::vector<SymbolCandidate> best;
    for (const auto& cand : all) {
        if (best.empty()) {
            best.push_back(cand);
            continue;
        }
        if (candidate_ranks_better(cand, best.front())) {
            best.clear();
            best.push_back(cand);
        } else if (!candidate_ranks_better(best.front(), cand) &&
                   ranges_equal(cand.outer_range, best.front().outer_range) &&
                   ranges_equal(cand.inner_range, best.front().inner_range)) {
            best.push_back(cand);
        }
    }

    if (best.size() > 1) {
        std::vector<SymbolCandidate> preferred;
        for (const auto& cand : best) {
            if (cand.explicitly_preferred) {
                preferred.push_back(cand);
            }
        }
        if (!preferred.empty()) {
            return preferred;
        }
    }
    return best;
}

void collect_overlapping_symbols(const Json& symbols,
                                 const Json& target_range,
                                 std::vector<const Json*>& out) {
    if (!symbols.is_array()) return;
    for (const auto& sym : symbols) {
        if (!sym.is_object()) continue;
        const bool has_range = sym.contains("range") && is_valid_range(sym["range"]);
        const bool has_sel = sym.contains("selectionRange") && is_valid_range(sym["selectionRange"]);
        if (has_range || has_sel) {
            const Json& outer = has_range ? sym["range"] : sym["selectionRange"];
            if (ranges_overlap(outer, target_range)) {
                out.push_back(&sym);
            }
        }
        if (const auto children_it = sym.find("children");
            children_it != sym.end() && children_it->is_array()) {
            collect_overlapping_symbols(*children_it, target_range, out);
        }
    }
}

std::optional<Json> normalize_location(const Session& session, const Json& item) {
    if (!item.is_object()) return std::nullopt;
    if (const auto uri_it = item.find("uri");
        uri_it != item.end() && uri_it->is_string() && !uri_it->get_ref<const string&>().empty()) {
        if (const auto range_it = item.find("range");
            range_it != item.end() && is_valid_range(*range_it)) {
            if (session.local_provider)
                return cxlsp_location(session, Json{{"uri", *uri_it}, {"range", *range_it}});
            return Json{{"uri", resolve_output_uri(session, uri_it->get<string>())},
                        {"range", *range_it}};
        }
    }
    if (const auto turi_it = item.find("targetUri");
        turi_it != item.end() && turi_it->is_string() && !turi_it->get_ref<const string&>().empty()) {
        const auto tsel_it = item.find("targetSelectionRange");
        const auto trange_it = item.find("targetRange");
        const Json* chosen = nullptr;
        if (tsel_it != item.end() && is_valid_range(*tsel_it)) {
            chosen = &(*tsel_it);
        } else if (trange_it != item.end() && is_valid_range(*trange_it)) {
            chosen = &(*trange_it);
        }
        if (chosen != nullptr) {
            if (session.local_provider)
                return cxlsp_location(session, Json{{"uri", *turi_it}, {"range", *chosen}});
            return Json{{"uri", resolve_output_uri(session, turi_it->get<string>())},
                        {"range", *chosen}};
        }
    }
    return std::nullopt;
}

// A declaration with explicit binding evidence must resolve against that
// exact current destination. Unversioned ordinary Locations remain explicit
// provider observations, not inferred current document identity.
std::optional<Json> normalize_declaration_location(const Session& session, const Json& item) {
    auto mapped = normalize_location(session, item);
    if (!mapped || !item.is_object()) return std::nullopt;
    if (!item.contains("version") && !item.contains("sourceText")) return mapped;
    if (!item.contains("uri") || !item.at("uri").is_string() ||
        canonical_uri_key(item.at("uri").get_ref<const string&>()) !=
        canonical_uri_key(mapped->at("uri").get_ref<const string&>())) return std::nullopt;
    const auto open = find_object_entry(session.documents, item.at("uri").get_ref<const string&>());
    if (!open || !open->value->contains("text") || !open->value->at("text").is_string())
        return std::nullopt;
    const auto& doc = *open->value;
    if (item.contains("version") && (!item.at("version").is_number_integer() ||
        !doc.contains("version") || !doc.at("version").is_number_integer() ||
        item.at("version") != doc.at("version"))) return std::nullopt;
    if (item.contains("sourceText") && (!item.at("sourceText").is_string() ||
        item.at("sourceText") != doc.at("text"))) return std::nullopt;
    try {
        const auto& text = doc.at("text").get_ref<const string&>();
        const auto& range = mapped->at("range");
        const auto begin = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        if (begin > end || offset_position(text, begin) != range.at("start") ||
            offset_position(text, end) != range.at("end")) return std::nullopt;
    } catch (const std::exception&) { return std::nullopt; }
    return mapped;
}

string location_dedup_key(const Json& loc) {
    return canonical_uri_key(loc["uri"].get_ref<const string&>()) + "|" +
           std::to_string(loc["range"]["start"]["line"].get<std::int64_t>()) + ":" +
           std::to_string(loc["range"]["start"]["character"].get<std::int64_t>()) + "-" +
           std::to_string(loc["range"]["end"]["line"].get<std::int64_t>()) + ":" +
           std::to_string(loc["range"]["end"]["character"].get<std::int64_t>());
}

void append_locations_field(const Session& session,
                            const Json& sym,
                            const char* field,
                            std::vector<Json>& out,
                            std::set<string>& seen) {
    const auto it = sym.find(field);
    if (it == sym.end()) return;
    auto add_one = [&](const Json& entry) {
        auto norm = std::string_view(field) == "declaration" ?
            normalize_declaration_location(session, entry) : normalize_location(session, entry);
        if (norm) {
            const string key = location_dedup_key(*norm);
            if (seen.insert(key).second) {
                out.push_back(std::move(*norm));
            }
        }
    };
    if (it->is_array()) {
        for (const auto& entry : *it) add_one(entry);
    } else if (it->is_object()) {
        add_one(*it);
    }
}

int read_symbol_kind(const Json& sym) {
    if (const auto it = sym.find("kind"); it != sym.end() && it->is_number_integer()) {
        return it->get<int>();
    }
    return kDefaultSymbolKind;
}

void collect_document_symbols_hierarchical(const Json& symbols, Json& out) {
    if (!symbols.is_array()) return;
    for (const auto& sym : symbols) {
        if (!sym.is_object()) continue;
        const auto name_it = sym.find("name");
        if (name_it == sym.end() || !name_it->is_string() || name_it->get_ref<const string&>().empty()) {
            continue;
        }
        const bool has_range = sym.contains("range") && is_valid_range(sym["range"]);
        const bool has_sel = sym.contains("selectionRange") && is_valid_range(sym["selectionRange"]);
        if (!has_range && !has_sel) continue;
        const Json& range = has_range ? sym["range"] : sym["selectionRange"];
        const Json& sel_range = (has_sel && range_contains_range(range, sym["selectionRange"]))
                                    ? sym["selectionRange"]
                                    : range;
        Json entry{
            {"name", *name_it},
            {"kind", read_symbol_kind(sym)},
            {"range", range},
            {"selectionRange", sel_range}
        };
        if (const auto detail_it = sym.find("detail");
            detail_it != sym.end() && detail_it->is_string() && !detail_it->get_ref<const string&>().empty()) {
            entry["detail"] = *detail_it;
        }
        if (const auto tags_it = sym.find("tags"); tags_it != sym.end() && tags_it->is_array()) {
            entry["tags"] = *tags_it;
        }
        if (const auto dep_it = sym.find("deprecated"); dep_it != sym.end() && dep_it->is_boolean()) {
            entry["deprecated"] = *dep_it;
        }
        if (const auto children_it = sym.find("children");
            children_it != sym.end() && children_it->is_array() && !children_it->empty()) {
            Json child_out = Json::array();
            collect_document_symbols_hierarchical(*children_it, child_out);
            if (!child_out.empty()) {
                entry["children"] = std::move(child_out);
            }
        }
        out.push_back(std::move(entry));
    }
}

void collect_symbol_information_flat(const Json& symbols,
                                       const string& uri,
                                       const string& parent_container,
                                       const string& query,
                                       std::size_t limit,
                                       Json& out) {
    if (!symbols.is_array() || out.size() >= limit) return;
    for (const auto& sym : symbols) {
        if (out.size() >= limit) break;
        if (!sym.is_object()) continue;
        const auto name_it = sym.find("name");
        if (name_it == sym.end() || !name_it->is_string() || name_it->get_ref<const string&>().empty()) {
            continue;
        }
        const string& name = name_it->get_ref<const string&>();
        const bool has_range = sym.contains("range") && is_valid_range(sym["range"]);
        const bool has_sel = sym.contains("selectionRange") && is_valid_range(sym["selectionRange"]);
        if (!has_range && !has_sel) continue;
        const Json& range = has_range ? sym["range"] : sym["selectionRange"];
        const string container =
            (sym.contains("containerName") && sym["containerName"].is_string())
                ? sym["containerName"].get<string>()
                : parent_container;

        if (contains_icase(name, query)) {
            Json entry{
                {"name", name},
                {"kind", read_symbol_kind(sym)},
                {"location", Json{{"uri", uri}, {"range", range}}}
            };
            if (!container.empty()) {
                entry["containerName"] = container;
            }
            if (const auto tags_it = sym.find("tags"); tags_it != sym.end() && tags_it->is_array()) {
                entry["tags"] = *tags_it;
            }
            out.push_back(std::move(entry));
        }
        if (const auto children_it = sym.find("children");
            children_it != sym.end() && children_it->is_array()) {
            collect_symbol_information_flat(*children_it, uri, name, query, limit, out);
        }
    }
}

Json handle_document_symbol(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    if (!ctx.fact_doc) return Json::array();
    const auto syms_it = ctx.fact_doc->find("symbols");
    if (syms_it == ctx.fact_doc->end() || !syms_it->is_array()) return Json::array();

    bool hierarchical = true;
    if (session.client_capabilities.is_object()) {
        const auto td = session.client_capabilities.find("textDocument");
        if (td != session.client_capabilities.end() && td->is_object()) {
            const auto ds = td->find("documentSymbol");
            if (ds != td->end() && ds->is_object()) {
                const auto h = ds->find("hierarchicalDocumentSymbolSupport");
                if (h != ds->end() && h->is_boolean()) {
                    hierarchical = h->get<bool>();
                }
            }
        }
    }

    Json out = Json::array();
    if (hierarchical) {
        collect_document_symbols_hierarchical(*syms_it, out);
    } else {
        collect_symbol_information_flat(
            *syms_it, ctx.output_uri, "", "", (std::numeric_limits<std::size_t>::max)(), out);
    }
    return out;
}

Json handle_workspace_symbol(const Session& session, const Json& params) {
    string query;
    if (!params.is_null()) {
        if (!params.is_object()) {
            throw RpcFault(-32602, "Invalid params: expected object");
        }
        if (const auto q_it = params.find("query"); q_it != params.end() && !q_it->is_null()) {
            if (!q_it->is_string()) {
                throw RpcFault(-32602, "Invalid params: query must be a string");
            }
            query = q_it->get<string>();
        }
    }

    const std::size_t limit = resolve_limit(
        params,
        session,
        {"workspaceSymbols", "workspaceSymbol", "maxWorkspaceSymbols", "workspaceSymbolLimit"},
        kDefaultWorkspaceSymbolLimit);

    const auto docs_it = session.facts.find("documents");
    if (docs_it == session.facts.end() || !docs_it->is_object() || limit == 0) {
        return Json::array();
    }

    Json out = Json::array();
    for (const auto& [fact_uri, fact_doc] : docs_it->items()) {
        if (out.size() >= limit) break;
        if (!fact_doc.is_object()) continue;
        if (is_open_document_stale(session, fact_uri, fact_doc)) continue;
        const auto syms_it = fact_doc.find("symbols");
        if (syms_it == fact_doc.end() || !syms_it->is_array()) continue;
        const string out_uri = resolve_output_uri(session, fact_uri);
        collect_symbol_information_flat(*syms_it, out_uri, "", query, limit, out);
    }
    return out;
}

struct HoverPiece {
    string value;
    string kind = "markdown";
};

std::optional<HoverPiece> extract_hover_piece(const Json& hover) {
    if (hover.is_string()) {
        const auto& s = hover.get_ref<const string&>();
        if (s.empty()) return std::nullopt;
        return HoverPiece{s, "markdown"};
    }
    if (hover.is_object()) {
        if (const auto v_it = hover.find("value"); v_it != hover.end() && v_it->is_string()) {
            const auto& s = v_it->get_ref<const string&>();
            if (s.empty()) return std::nullopt;
            string kind = "markdown";
            if (const auto k_it = hover.find("kind"); k_it != hover.end() && k_it->is_string()) {
                kind = k_it->get<string>();
            }
            return HoverPiece{s, std::move(kind)};
        }
        if (const auto c_it = hover.find("contents"); c_it != hover.end()) {
            return extract_hover_piece(*c_it);
        }
    }
    return std::nullopt;
}

Json handle_hover(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    if (!ctx.fact_doc) return nullptr;

    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    std::vector<HoverPiece> pieces;
    std::set<string> seen_values;
    for (const auto& cand : candidates) {
        const auto it = cand.symbol->find("hover");
        if (it == cand.symbol->end()) continue;
        if (auto piece = extract_hover_piece(*it)) {
            if (seen_values.insert(piece->value).second) {
                pieces.push_back(std::move(*piece));
            }
        }
    }
    if (pieces.empty()) return nullptr;

    const Json& range = candidates.front().in_inner ? candidates.front().inner_range
                                                    : candidates.front().outer_range;
    if (pieces.size() == 1) {
        return Json{
            {"contents", Json{{"kind", pieces[0].kind}, {"value", pieces[0].value}}},
            {"range", range}
        };
    }
    string combined;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        if (i > 0) combined += "\n\n---\n\n";
        combined += pieces[i].value;
    }
    return Json{
        {"contents", Json{{"kind", "markdown"}, {"value", combined}}},
        {"range", range}
    };
}

Json handle_definition_or_declaration(const Session& session,
                                       const Json& params,
                                       const char* field) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    if (!ctx.fact_doc) return Json::array();

    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    std::vector<Json> locations;
    std::set<string> seen;
    for (const auto& cand : candidates) {
        append_locations_field(session, *cand.symbol, field, locations, seen);
    }
    if (std::string_view(field)=="declaration" && ctx.fact_doc->contains("types") && (*ctx.fact_doc)["types"].is_array()) {
        for (const auto& entry : (*ctx.fact_doc)["types"]) {
            if (!entry.is_object() || !entry.contains("cx") || !entry["cx"].is_object() || !entry.contains("range")) continue;
            const auto& range=entry["range"];
            if (!is_valid_range(range) || !position_in_range_strict(pos,range)) continue;
            const auto& extension=entry["cx"];
            const auto meaning=extension.value("rangeMeaning",string{});
            if (extension.value("origin",string{})!="cxc.editor-facts.v1" ||
                (meaning!="compiler-source-point" && meaning!="compiler-identifier-byte-range")) continue;
            append_locations_field(session, extension, "declarations", locations, seen);
        }
    }
    Json out = Json::array();
    for (auto& loc : locations) {
        out.push_back(std::move(loc));
    }
    return out;
}

Json handle_references(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    const std::size_t limit = resolve_limit(
        params, session, {"references", "maxReferences", "referencesLimit"}, kDefaultReferencesLimit);
    if (!ctx.fact_doc || limit == 0) return Json::array();

    std::optional<bool> include_declaration;
    if (const auto ctx_it = params.find("context"); ctx_it != params.end() && !ctx_it->is_null()) {
        if (!ctx_it->is_object()) {
            throw RpcFault(-32602, "Invalid params: context must be an object");
        }
        if (const auto inc_it = ctx_it->find("includeDeclaration");
            inc_it != ctx_it->end() && !inc_it->is_null()) {
            if (!inc_it->is_boolean()) {
                throw RpcFault(-32602, "Invalid params: includeDeclaration must be boolean");
            }
            include_declaration = inc_it->get<bool>();
        }
    }

    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    std::vector<Json> locations;
    std::set<string> seen;
    std::set<string> decl_keys;

    if (include_declaration.has_value()) {
        std::vector<Json> decl_locs;
        std::set<string> tmp_seen;
        for (const auto& cand : candidates) {
            append_locations_field(session, *cand.symbol, "definition", decl_locs, tmp_seen);
            append_locations_field(session, *cand.symbol, "declaration", decl_locs, tmp_seen);
        }
        if (*include_declaration) {
            for (auto& loc : decl_locs) {
                const string key = location_dedup_key(loc);
                if (seen.insert(key).second) {
                    locations.push_back(std::move(loc));
                }
            }
        } else {
            decl_keys = std::move(tmp_seen);
        }
    }

    for (const auto& cand : candidates) {
        append_locations_field(session, *cand.symbol, "references", locations, seen);
    }

    Json out = Json::array();
    for (auto& loc : locations) {
        if (include_declaration.has_value() && !*include_declaration) {
            if (decl_keys.contains(location_dedup_key(loc))) continue;
        }
        out.push_back(std::move(loc));
        if (out.size() >= limit) break;
    }
    return out;
}

void collect_completion_items(const Json& source, std::vector<Json>& items, bool& incomplete) {
    if (source.is_object()) {
        if (const auto inc_it = source.find("isIncomplete");
            inc_it != source.end() && inc_it->is_boolean() && inc_it->get<bool>()) {
            incomplete = true;
        }
        if (const auto items_it = source.find("items"); items_it != source.end() && items_it->is_array()) {
            for (const auto& item : *items_it) {
                if (item.is_object() && item.contains("label") && item["label"].is_string()) {
                    items.push_back(item);
                }
            }
            return;
        }
        if (source.contains("label") && source["label"].is_string()) {
            items.push_back(source);
        }
    } else if (source.is_array()) {
        for (const auto& item : source) {
            if (item.is_object() && item.contains("label") && item["label"].is_string()) {
                items.push_back(item);
            }
        }
    }
}

Json handle_completion(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    const std::size_t limit = resolve_limit(
        params, session, {"completion", "completions", "maxCompletions", "completionLimit"}, kDefaultCompletionLimit);
    if (!ctx.fact_doc) {
        return Json{{"isIncomplete", false}, {"items", Json::array()}};
    }

    std::vector<Json> collected;
    bool incomplete = false;

    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    for (const auto& cand : candidates) {
        if (const auto it = cand.symbol->find("completion"); it != cand.symbol->end()) {
            collect_completion_items(*it, collected, incomplete);
        }
    }
    if (const auto doc_comp = ctx.fact_doc->find("completions"); doc_comp != ctx.fact_doc->end()) {
        if (doc_comp->is_array()) {
            for (const auto& item : *doc_comp) {
                if (!item.is_object()) continue;
                if (const auto r_it = item.find("range"); r_it != item.end() && is_valid_range(*r_it)) {
                    if (!position_in_range_inclusive(pos, *r_it)) continue;
                }
                collect_completion_items(item, collected, incomplete);
            }
        } else if (doc_comp->is_object()) {
            if (!doc_comp->contains("range") || !is_valid_range((*doc_comp)["range"]) ||
                position_in_range_inclusive(pos, (*doc_comp)["range"])) {
                collect_completion_items(*doc_comp, collected, incomplete);
            }
        }
    }

    Json out_items = Json::array();
    std::set<string> seen;
    for (auto& item : collected) {
        const string key = item["label"].get<string>() + "|" +
                           (item.contains("detail") && item["detail"].is_string()
                                ? item["detail"].get<string>()
                                : string{});
        if (!seen.insert(key).second) continue;
        if (out_items.size() >= limit) {
            incomplete = true;
            break;
        }
        out_items.push_back(std::move(item));
    }

    return Json{{"isIncomplete", incomplete}, {"items", std::move(out_items)}};
}

Json handle_signature_help(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    if (!ctx.fact_doc) return nullptr;

    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    Json signatures = Json::array();
    std::set<string> seen_labels;
    std::optional<std::int64_t> active_sig;
    std::optional<std::int64_t> active_param;

    for (const auto& cand : candidates) {
        const auto it = cand.symbol->find("signature");
        if (it == cand.symbol->end() || !it->is_object()) continue;
        if (const auto sigs_it = it->find("signatures");
            sigs_it != it->end() && sigs_it->is_array()) {
            for (const auto& s : *sigs_it) {
                if (s.is_object() && s.contains("label") && s["label"].is_string()) {
                    if (seen_labels.insert(s["label"].get<string>()).second) {
                        signatures.push_back(s);
                    }
                }
            }
            if (!active_sig) active_sig = read_integer_field(*it, "activeSignature");
            if (!active_param) active_param = read_integer_field(*it, "activeParameter");
        } else if (it->contains("label") && (*it)["label"].is_string()) {
            if (seen_labels.insert((*it)["label"].get<string>()).second) {
                signatures.push_back(*it);
            }
            if (!active_sig) active_sig = read_integer_field(*it, "activeSignature");
            if (!active_param) active_param = read_integer_field(*it, "activeParameter");
        }
    }

    if (signatures.empty()) return nullptr;
    Json out{{"signatures", std::move(signatures)}};
    if (active_sig && *active_sig >= 0 && static_cast<std::size_t>(*active_sig) < out["signatures"].size()) {
        out["activeSignature"] = *active_sig;
    } else {
        out["activeSignature"] = 0;
    }
    if (active_param && *active_param >= 0) {
        out["activeParameter"] = *active_param;
    }
    return out;
}

string symbol_identity_key(const Json& sym) {
    for (const char* id_field : {"usr", "id", "symbolId"}) {
        if (const auto it = sym.find(id_field); it != sym.end()) {
            if (it->is_string() && !it->get_ref<const string&>().empty()) {
                return string(id_field) + ":" + it->get_ref<const string&>();
            }
            if (it->is_number_integer()) {
                return string(id_field) + ":" + std::to_string(it->get<std::int64_t>());
            }
        }
    }
    string key = (sym.contains("name") && sym["name"].is_string()) ? sym["name"].get<string>() : string{};
    key += "|";
    key += std::to_string(read_symbol_kind(sym));
    key += "|";
    if (sym.contains("detail") && sym["detail"].is_string()) {
        key += sym["detail"].get<string>();
    }
    if (sym.contains("definition")) {
        key += "|";
        key += sym["definition"].dump();
    }
    return key;
}

struct RenameEvidence {
    string placeholder;
    Json prepare_range;
    std::vector<Json> locations;
};

std::optional<RenameEvidence> collect_rename_evidence(const Session& session,
                                                      const DocumentContext& ctx,
                                                      const Json& pos) {
    if (!ctx.fact_doc) return std::nullopt;
    const auto candidates = select_smallest_candidates(*ctx.fact_doc, pos);
    if (candidates.empty()) return std::nullopt;

    const string first_id = symbol_identity_key(*candidates.front().symbol);
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        if (symbol_identity_key(*candidates[i].symbol) != first_id) {
            // Ambiguous overload identities cannot be safely renamed.
            return std::nullopt;
        }
    }

    const auto& primary = candidates.front();
    const auto name_it = primary.symbol->find("name");
    if (name_it == primary.symbol->end() || !name_it->is_string() || name_it->get_ref<const string&>().empty()) {
        return std::nullopt;
    }
    const bool has_explicit_sel =
        primary.symbol->contains("selectionRange") && is_valid_range((*primary.symbol)["selectionRange"]);
    const Json& ident_range = has_explicit_sel ? primary.inner_range : primary.outer_range;
    if (!position_in_range_inclusive(pos, ident_range)) {
        return std::nullopt;
    }

    std::vector<Json> explicit_locs;
    std::set<string> seen;
    for (const auto& cand : candidates) {
        append_locations_field(session, *cand.symbol, "references", explicit_locs, seen);
        append_locations_field(session, *cand.symbol, "definition", explicit_locs, seen);
        append_locations_field(session, *cand.symbol, "declaration", explicit_locs, seen);
    }

    if (explicit_locs.empty()) {
        return std::nullopt;
    }

    RenameEvidence evidence;
    evidence.placeholder = name_it->get<string>();
    evidence.prepare_range = ident_range;

    std::set<string> final_seen;
    auto add_final = [&](Json loc) {
        // Narrow full outer symbol range to selectionRange so edits do not overwrite multi-line bodies.
        if (has_explicit_sel &&
            canonical_uri_key(loc["uri"].get_ref<const string&>()) == canonical_uri_key(ctx.output_uri) &&
            ranges_equal(loc["range"], primary.outer_range) &&
            !ranges_equal(primary.inner_range, primary.outer_range)) {
            loc["range"] = primary.inner_range;
        }
        const string key = location_dedup_key(loc);
        if (final_seen.insert(key).second) {
            evidence.locations.push_back(std::move(loc));
        }
    };

    for (auto& loc : explicit_locs) {
        add_final(std::move(loc));
    }
    if (has_explicit_sel) {
        add_final(Json{{"uri", ctx.output_uri}, {"range", primary.inner_range}});
    }
    return evidence;
}

Json handle_prepare_rename(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    const auto evidence = collect_rename_evidence(session, ctx, pos);
    if (!evidence) return nullptr;
    return Json{{"range", evidence->prepare_range}, {"placeholder", evidence->placeholder}};
}

Json handle_rename(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json pos = extract_position(params);
    const auto new_name_it = params.find("newName");
    if (new_name_it == params.end() || !new_name_it->is_string() ||
        new_name_it->get_ref<const string&>().empty()) {
        throw RpcFault(-32602, "Invalid params: missing or empty newName");
    }
    const string& new_name = new_name_it->get_ref<const string&>();

    const auto evidence = collect_rename_evidence(session, ctx, pos);
    if (!evidence) return nullptr;

    std::vector<string> uri_order;
    std::vector<std::pair<string, std::vector<Json>>> grouped;
    for (const auto& loc : evidence->locations) {
        const string& target_uri = loc["uri"].get_ref<const string&>();
        ensure_target_uri_not_stale(session, target_uri);
        const string canon = canonical_uri_key(target_uri);
        std::size_t idx = grouped.size();
        for (std::size_t i = 0; i < grouped.size(); ++i) {
            if (uri_order[i] == canon) {
                idx = i;
                break;
            }
        }
        if (idx == grouped.size()) {
            uri_order.push_back(canon);
            grouped.emplace_back(target_uri, std::vector<Json>{});
        }
        grouped[idx].second.push_back(Json{{"range", loc["range"]}, {"newText", new_name}});
    }

    for (auto& [uri, edits] : grouped) {
        (void)uri;
        std::sort(edits.begin(), edits.end(), [](const Json& a, const Json& b) {
            const int cmp = compare_positions(a["range"]["start"], b["range"]["start"]);
            if (cmp != 0) return cmp > 0;
            return compare_positions(a["range"]["end"], b["range"]["end"]) > 0;
        });
    }

    bool use_document_changes = true;
    if (session.client_capabilities.is_object()) {
        if (const auto ws_it = session.client_capabilities.find("workspace");
            ws_it != session.client_capabilities.end() && ws_it->is_object()) {
            if (const auto we_it = ws_it->find("workspaceEdit");
                we_it != ws_it->end() && we_it->is_object()) {
                if (const auto dc_it = we_it->find("documentChanges");
                    dc_it != we_it->end() && dc_it->is_boolean()) {
                    use_document_changes = dc_it->get<bool>();
                }
            }
        }
    }

    if (!use_document_changes) {
        Json changes = Json::object();
        for (auto& [uri, edits] : grouped) {
            Json arr = Json::array();
            for (auto& edit : edits) arr.push_back(std::move(edit));
            changes[uri] = std::move(arr);
        }
        return Json{{"changes", std::move(changes)}};
    }

    Json doc_changes = Json::array();
    for (auto& [uri, edits] : grouped) {
        Json arr = Json::array();
        for (auto& edit : edits) arr.push_back(std::move(edit));
        doc_changes.push_back(Json{
            {"textDocument", Json{{"uri", uri}, {"version", read_version_for_uri(session, uri)}}},
            {"edits", std::move(arr)}
        });
    }
    return Json{{"documentChanges", std::move(doc_changes)}};
}

Json handle_diagnostic(const Session& session, const Json& params) {
    const DocumentContext ctx = resolve_document_context(session, params);
    if (!ctx.fact_doc) {
        return Json{{"kind", "full"}, {"items", Json::array()}};
    }
    Json items = Json::array();
    if (const auto diag_it = ctx.fact_doc->find("diagnostics");
        diag_it != ctx.fact_doc->end() && diag_it->is_array()) {
        for (const auto& d : *diag_it) {
            if (d.is_object()) items.push_back(d);
        }
    }
    Json out{{"kind", "full"}, {"items", std::move(items)}};
    if (const auto rid_it = ctx.fact_doc->find("diagnosticResultId");
        rid_it != ctx.fact_doc->end() && rid_it->is_string()) {
        out["resultId"] = *rid_it;
    }
    return out;
}

bool doc_has_any_formatting_key(const Json& obj) {
    if (!obj.is_object()) return false;
    for (const char* key : {"formatting", "formattingEdits", "edits", "rangeFormatting"}) {
        if (const auto it = obj.find(key); it != obj.end() && (it->is_array() || it->is_object())) {
            return true;
        }
    }
    return false;
}

bool has_formatting_facts(const Session& session) {
    if (!session.facts.is_object()) return false;
    if (doc_has_any_formatting_key(session.facts)) return true;
    if (const auto docs_it = session.facts.find("documents");
        docs_it != session.facts.end() && docs_it->is_object()) {
        for (const auto& [uri, doc] : docs_it->items()) {
            (void)uri;
            if (doc_has_any_formatting_key(doc)) return true;
        }
    }
    return false;
}

void collect_text_edits(const Json& source, const Json* filter_range, Json& out) {
    auto push_edit = [&](const Json& edit) {
        if (!edit.is_object()) return;
        const auto r_it = edit.find("range");
        const auto t_it = edit.find("newText");
        if (r_it == edit.end() || t_it == edit.end()) return;
        if (!is_valid_range(*r_it) || !t_it->is_string()) return;
        if (filter_range && !ranges_overlap(*r_it, *filter_range)) return;
        out.push_back(Json{{"range", *r_it}, {"newText", *t_it}});
    };

    if (source.is_array()) {
        for (const auto& item : source) {
            if (item.is_object() && item.contains("edits") && item["edits"].is_array()) {
                if (filter_range && item.contains("range") && is_valid_range(item["range"]) &&
                    !ranges_overlap(item["range"], *filter_range)) {
                    continue;
                }
                for (const auto& sub : item["edits"]) push_edit(sub);
            } else {
                push_edit(item);
            }
        }
    } else if (source.is_object()) {
        if (const auto edits_it = source.find("edits");
            edits_it != source.end() && edits_it->is_array()) {
            for (const auto& item : *edits_it) push_edit(item);
        } else {
            push_edit(source);
        }
    }
}

Json handle_formatting(const Session& session, const Json& params, bool ranged) {
    if (!has_formatting_facts(session)) {
        throw RpcFault(-32601,
                       "Formatting is unsupported without explicit provider edits in facts");
    }
    const DocumentContext ctx = resolve_document_context(session, params);
    std::optional<Json> filter_range;
    if (ranged) {
        filter_range = extract_range(params);
    }
    if (!ctx.fact_doc) return Json::array();

    Json out = Json::array();
    if (ranged) {
        if (const auto rf_it = ctx.fact_doc->find("rangeFormatting"); rf_it != ctx.fact_doc->end()) {
            collect_text_edits(*rf_it, &(*filter_range), out);
            return out;
        }
    }
    for (const char* key : {"formatting", "formattingEdits", "edits"}) {
        if (const auto it = ctx.fact_doc->find(key); it != ctx.fact_doc->end()) {
            collect_text_edits(*it, filter_range ? &(*filter_range) : nullptr, out);
            break;
        }
    }
    return out;
}

bool symbols_have_code_actions(const Json& symbols) {
    if (!symbols.is_array()) return false;
    for (const auto& sym : symbols) {
        if (!sym.is_object()) continue;
        if (sym.contains("codeActions") || sym.contains("codeAction")) return true;
        if (const auto ch = sym.find("children"); ch != sym.end() && symbols_have_code_actions(*ch)) {
            return true;
        }
    }
    return false;
}

bool has_code_action_facts(const Session& session) {
    if (!session.facts.is_object()) return false;
    if (session.facts.contains("codeActions") || session.facts.contains("codeAction")) return true;
    if (const auto docs_it = session.facts.find("documents");
        docs_it != session.facts.end() && docs_it->is_object()) {
        for (const auto& [uri, doc] : docs_it->items()) {
            (void)uri;
            if (!doc.is_object()) continue;
            if (doc.contains("codeActions") || doc.contains("codeAction")) return true;
            if (const auto syms = doc.find("symbols");
                syms != doc.end() && symbols_have_code_actions(*syms)) {
                return true;
            }
        }
    }
    return false;
}

std::optional<Json> normalize_workspace_edit(const Session& session, const Json& edit) {
    if (!edit.is_object()) return std::nullopt;
    Json normalized = Json::object();
    bool has_any = false;

    if (const auto dc_it = edit.find("documentChanges"); dc_it != edit.end() && dc_it->is_array()) {
        Json out_dc = Json::array();
        for (const auto& item : *dc_it) {
            if (!item.is_object()) continue;
            const auto td_it = item.find("textDocument");
            const auto edits_it = item.find("edits");
            if (td_it == item.end() || !td_it->is_object() || edits_it == item.end() || !edits_it->is_array()) {
                continue;
            }
            const auto uri_it = td_it->find("uri");
            if (uri_it == td_it->end() || !uri_it->is_string() || uri_it->get_ref<const string&>().empty()) {
                continue;
            }
            const string& raw_uri = uri_it->get_ref<const string&>();
            ensure_target_uri_not_stale(session, raw_uri);
            const string out_uri = resolve_output_uri(session, raw_uri);
            Json valid_edits = Json::array();
            collect_text_edits(*edits_it, nullptr, valid_edits);
            if (valid_edits.empty()) continue;
            Json version = read_version_for_uri(session, out_uri);
            if (version.is_null() && td_it->contains("version") && (*td_it)["version"].is_number_integer()) {
                version = (*td_it)["version"];
            }
            out_dc.push_back(Json{
                {"textDocument", Json{{"uri", out_uri}, {"version", version}}},
                {"edits", std::move(valid_edits)}
            });
        }
        if (!out_dc.empty()) {
            normalized["documentChanges"] = std::move(out_dc);
            has_any = true;
        }
    }

    if (const auto ch_it = edit.find("changes"); ch_it != edit.end() && ch_it->is_object()) {
        Json out_ch = Json::object();
        for (const auto& [raw_uri, raw_edits] : ch_it->items()) {
            ensure_target_uri_not_stale(session, raw_uri);
            const string out_uri = resolve_output_uri(session, raw_uri);
            Json valid_edits = Json::array();
            collect_text_edits(raw_edits, nullptr, valid_edits);
            if (!valid_edits.empty()) {
                out_ch[out_uri] = std::move(valid_edits);
            }
        }
        if (!out_ch.empty()) {
            normalized["changes"] = std::move(out_ch);
            has_any = true;
        }
    }

    if (!has_any) return std::nullopt;
    return normalized;
}

bool kind_matches_only_filter(const Json& action, const std::vector<string>& only_kinds) {
    if (only_kinds.empty()) return true;
    const auto k_it = action.find("kind");
    if (k_it == action.end() || !k_it->is_string()) return false;
    const string& kind = k_it->get_ref<const string&>();
    for (const auto& prefix : only_kinds) {
        if (kind == prefix ||
            (kind.size() > prefix.size() && kind.compare(0, prefix.size(), prefix) == 0 &&
             kind[prefix.size()] == '.')) {
            return true;
        }
    }
    return false;
}

Json handle_code_action(const Session& session, const Json& params) {
    if (!has_code_action_facts(session)) {
        throw RpcFault(-32601,
                       "Code actions are unsupported without explicit provider edits in facts");
    }
    const DocumentContext ctx = resolve_document_context(session, params);
    const Json req_range = extract_range(params);
    if (!ctx.fact_doc) return Json::array();

    std::vector<string> only_kinds;
    if (const auto ctx_it = params.find("context"); ctx_it != params.end() && ctx_it->is_object()) {
        if (const auto only_it = ctx_it->find("only"); only_it != ctx_it->end() && only_it->is_array()) {
            for (const auto& k : *only_it) {
                if (k.is_string()) only_kinds.push_back(k.get<string>());
            }
        }
    }

    std::vector<const Json*> raw_actions;
    auto gather = [&](const Json& container) {
        for (const char* key : {"codeActions", "codeAction"}) {
            if (const auto it = container.find(key); it != container.end()) {
                if (it->is_array()) {
                    for (const auto& a : *it) raw_actions.push_back(&a);
                } else if (it->is_object()) {
                    raw_actions.push_back(&(*it));
                }
            }
        }
    };
    gather(*ctx.fact_doc);
    if (const auto syms_it = ctx.fact_doc->find("symbols");
        syms_it != ctx.fact_doc->end() && syms_it->is_array()) {
        std::vector<const Json*> overlapping;
        collect_overlapping_symbols(*syms_it, req_range, overlapping);
        for (const Json* sym : overlapping) {
            gather(*sym);
        }
    }

    Json out = Json::array();
    std::set<string> seen_actions;
    for (const Json* raw : raw_actions) {
        if (!raw->is_object()) continue;
        const auto title_it = raw->find("title");
        if (title_it == raw->end() || !title_it->is_string() || title_it->get_ref<const string&>().empty()) {
            continue;
        }
        if (const auto r_it = raw->find("range"); r_it != raw->end() && is_valid_range(*r_it)) {
            if (!ranges_overlap(*r_it, req_range)) continue;
        }
        if (!kind_matches_only_filter(*raw, only_kinds)) continue;

        const auto edit_it = raw->find("edit");
        if (edit_it == raw->end()) continue;
        auto norm_edit = normalize_workspace_edit(session, *edit_it);
        if (!norm_edit) continue;

        Json action{
            {"title", *title_it},
            {"edit", std::move(*norm_edit)}
        };
        if (const auto k_it = raw->find("kind"); k_it != raw->end() && k_it->is_string()) {
            action["kind"] = *k_it;
        }
        if (const auto d_it = raw->find("diagnostics"); d_it != raw->end() && d_it->is_array()) {
            action["diagnostics"] = *d_it;
        }
        if (const auto p_it = raw->find("isPreferred"); p_it != raw->end() && p_it->is_boolean()) {
            action["isPreferred"] = *p_it;
        }
        const string dedup = action["title"].get<string>() + "|" + action["edit"].dump();
        if (seen_actions.insert(dedup).second) {
            out.push_back(std::move(action));
        }
    }
    return out;
}

} // namespace

std::optional<Json> explicit_stable_declaration_locations(const Session& session, const Json& params) {
    const auto ctx = resolve_document_context(session, params);
    if (!ctx.fact_doc) return std::nullopt;
    const auto candidates = select_smallest_candidates(*ctx.fact_doc, extract_position(params));
    std::vector<const Json*> selected;
    for (const auto& candidate : candidates) {
        const auto& symbol = *candidate.symbol;
        if (!symbol.contains("declaration") || symbol.at("declaration").is_null() ||
            !symbol.contains("identity") || !symbol.at("identity").is_object()) continue;
        const auto& identity = symbol.at("identity");
        if (!identity.contains("provider") || !identity.at("provider").is_string() ||
            identity.at("provider").get_ref<const string&>().empty() ||
            !identity.contains("id") || !identity.at("id").is_string() ||
            identity.at("id").get_ref<const string&>().empty()) continue;
        selected.push_back(&symbol);
    }
    if (selected.empty()) return std::nullopt;
    if (ctx.open_doc && ctx.fact_doc->contains("sourceText") &&
        (!ctx.open_doc->contains("text") || ctx.fact_doc->at("sourceText") != ctx.open_doc->at("text")))
        return Json::array();
    std::vector<Json> locations;
    std::set<string> seen;
    // Distinct stable identities selected ambiguously cannot authorize a
    // target, even if their displayed source ranges are identical.
    const auto& identity = selected.front()->at("identity");
    for (const auto* symbol : selected) {
        if (symbol->at("identity") != identity) return Json::array();
        append_locations_field(session, *symbol, "declaration", locations, seen);
    }
    return Json(locations);
}

Json lsp_features(Session& session, const string& method, const Json& params) {
    if (method == "textDocument/documentSymbol") {
        return handle_document_symbol(session, params);
    }
    if (method == "workspace/symbol") {
        return handle_workspace_symbol(session, params);
    }
    if (method == "textDocument/hover") {
        return handle_hover(session, params);
    }
    if (method == "textDocument/definition") {
        return handle_definition_or_declaration(session, params, "definition");
    }
    if (method == "textDocument/declaration") {
        if (auto declared = explicit_stable_declaration_locations(session, params)) return *declared;
        return handle_definition_or_declaration(session, params, "declaration");
    }
    if (method == "textDocument/references") {
        return handle_references(session, params);
    }
    if (method == "textDocument/completion") {
        return handle_completion(session, params);
    }
    if (method == "textDocument/signatureHelp") {
        return handle_signature_help(session, params);
    }
    if (method == "textDocument/prepareRename") {
        return handle_prepare_rename(session, params);
    }
    if (method == "textDocument/rename") {
        return handle_rename(session, params);
    }
    if (method == "textDocument/diagnostic") {
        return handle_diagnostic(session, params);
    }
    if (method == "textDocument/formatting") {
        return handle_formatting(session, params, false);
    }
    if (method == "textDocument/rangeFormatting") {
        return handle_formatting(session, params, true);
    }
    if (method == "textDocument/codeAction") {
        return handle_code_action(session, params);
    }
    throw RpcFault(-32601, "Unsupported LSP feature method: " + method);
}

} // namespace cx::editor
