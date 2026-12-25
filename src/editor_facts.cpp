// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "editor_lint.hpp"
#include "pattern_consumers.hpp"
#include "editor_tsp_python_type_records.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t kMaxDocuments = 4096;
constexpr std::size_t kMaxSymbolsPerDoc = 16384;
constexpr std::size_t kMaxDiagnosticsPerDoc = 4096;
constexpr std::size_t kMaxEmittedDiagnostics = 2048;
constexpr std::size_t kMaxTypesPerDoc = 16384;
constexpr std::size_t kMaxSemanticTokensPerDoc = 65536;
constexpr std::size_t kMaxImportsPerDoc = 4096;
constexpr std::size_t kMaxSearchPathsPerUri = 1024;
constexpr std::size_t kMaxSourceMapEntries = 65536;
constexpr std::size_t kMaxLocationsPerEntry = 1024;
constexpr std::size_t kMaxRelatedInformation = 64;
constexpr std::size_t kMaxUriBytes = 16384;
constexpr std::size_t kMaxStringBytes = 1024u * 1024u;
constexpr std::size_t kMaxJsonDepth = 32;
constexpr std::size_t kMaxJsonNodes = 500000;
constexpr std::int64_t kMaxPositionCoord = 10000000;

void validate_json_complexity(const Json& value, std::size_t depth, std::size_t& nodes) {
    if (depth > kMaxJsonDepth) {
        cx::fail("editor.oversize_facts", "JSON structure exceeds maximum nesting depth.");
    }
    if (++nodes > kMaxJsonNodes) {
        cx::fail("editor.oversize_facts", "JSON structure exceeds maximum node count.");
    }
    if (value.is_string()) {
        if (value.get_ref<const string&>().size() > kMaxStringBytes) {
            cx::fail("editor.oversize_facts", "String value exceeds maximum allowed byte length.");
        }
        return;
    }
    if (value.is_array()) {
        for (const auto& item : value) {
            validate_json_complexity(item, depth + 1, nodes);
        }
        return;
    }
    if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (it.key().size() > kMaxUriBytes) {
                cx::fail("editor.oversize_facts", "Object key exceeds maximum allowed byte length.");
            }
            validate_json_complexity(it.value(), depth + 1, nodes);
        }
    }
}

std::optional<std::int64_t> parse_int64(const Json& value) {
    if (!value.is_number_integer()) {
        return std::nullopt;
    }
    if (value.is_number_unsigned()) {
        const auto u = value.get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        return static_cast<std::int64_t>(u);
    }
    return value.get<std::int64_t>();
}

std::int64_t require_int64(const Json& value, const char* field_name) {
    const auto parsed = parse_int64(value);
    if (!parsed.has_value()) {
        cx::fail("editor.invalid_facts", string("Expected integer for ") + field_name + ".");
    }
    return *parsed;
}

string require_string(const Json& value, const char* field_name, std::size_t max_bytes = kMaxStringBytes) {
    if (!value.is_string()) {
        cx::fail("editor.invalid_facts", string("Expected string for ") + field_name + ".");
    }
    const string& s = value.get_ref<const string&>();
    if (s.size() > max_bytes) {
        cx::fail("editor.oversize_facts", string("String exceeds maximum length for ") + field_name + ".");
    }
    return s;
}

string ascii_lower(std::string_view sv) {
    string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool is_ascii_alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool is_ascii_alnum(char c) {
    return is_ascii_alpha(c) || (c >= '0' && c <= '9');
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool has_control_chars(std::string_view sv) {
    for (unsigned char c : sv) {
        if (c < 0x20 || c == 0x7f) {
            return true;
        }
    }
    return false;
}

bool is_unreserved_uri_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~';
}

string percent_decode(std::string_view sv) {
    string out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] == '%' && i + 2 < sv.size()) {
            const int hi = hex_value(sv[i + 1]);
            const int lo = hex_value(sv[i + 2]);
            if (hi >= 0 && lo >= 0) {
                const char decoded = static_cast<char>((hi << 4) | lo);
                out.push_back(decoded);
                i += 2;
                continue;
            }
        }
        out.push_back(sv[i]);
    }
    return out;
}

string percent_encode_path(std::string_view path, bool keep_drive_colon) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    string out;
    out.reserve(path.size());
    for (std::size_t i = 0; i < path.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(path[i]);
        if (c == '/' || is_unreserved_uri_char(c)) {
            out.push_back(static_cast<char>(c));
        } else if (keep_drive_colon && c == ':' && i == 2 && path[0] == '/' && is_ascii_alpha(path[1])) {
            out.push_back(':');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

string normalize_posix_dot_segments(std::string_view path) {
    std::vector<string> segments;
    std::size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') {
            ++i;
        }
        if (i >= path.size()) {
            break;
        }
        std::size_t j = i;
        while (j < path.size() && path[j] != '/') {
            ++j;
        }
        const std::string_view seg = path.substr(i, j - i);
        if (seg == ".") {
        } else if (seg == "..") {
            if (!segments.empty()) {
                const bool is_drive_root = segments.size() == 1 && segments[0].size() == 2 &&
                                           is_ascii_alpha(segments[0][0]) && segments[0][1] == ':';
                if (!is_drive_root) {
                    segments.pop_back();
                }
            }
        } else {
            segments.emplace_back(seg);
        }
        i = j;
    }
    string result = "/";
    for (std::size_t k = 0; k < segments.size(); ++k) {
        if (k > 0) {
            result.push_back('/');
        }
        result += segments[k];
    }
    return result;
}

std::optional<std::string_view> extract_uri_scheme(std::string_view s) {
    if (s.size() < 3 || !is_ascii_alpha(s[0])) {
        return std::nullopt;
    }
    std::size_t colon = s.find(':');
    if (colon == std::string_view::npos || colon < 2) {
        return std::nullopt;
    }
    for (std::size_t i = 1; i < colon; ++i) {
        const char c = s[i];
        if (!is_ascii_alnum(c) && c != '+' && c != '-' && c != '.') {
            return std::nullopt;
        }
    }
    return s.substr(0, colon);
}

std::optional<string> try_normalize_uri_or_abs_path(std::string_view raw) {
    if (raw.empty() || raw.size() > kMaxUriBytes || has_control_chars(raw)) {
        return std::nullopt;
    }

    // Windows drive path: C:\... or C:/...
    if (raw.size() >= 3 && is_ascii_alpha(raw[0]) && raw[1] == ':' && (raw[2] == '\\' || raw[2] == '/')) {
        string path;
        path.reserve(raw.size() + 1);
        path.push_back('/');
        path.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(raw[0]))));
        path.push_back(':');
        for (std::size_t i = 2; i < raw.size(); ++i) {
            path.push_back(raw[i] == '\\' ? '/' : raw[i]);
        }
        const string clean = normalize_posix_dot_segments(path);
        return string("file://") + percent_encode_path(clean, true);
    }

    // UNC path: \\server\share\...
    if (raw.size() >= 3 && raw[0] == '\\' && raw[1] == '\\') {
        string slash;
        slash.reserve(raw.size());
        for (std::size_t i = 2; i < raw.size(); ++i) {
            slash.push_back(raw[i] == '\\' ? '/' : raw[i]);
        }
        const std::size_t sep = slash.find('/');
        if (sep == string::npos || sep == 0) {
            return std::nullopt;
        }
        const string host = slash.substr(0, sep);
        const string rest = normalize_posix_dot_segments(slash.substr(sep));
        return string("file://") + host + percent_encode_path(rest, false);
    }

    // POSIX absolute path: /...
    if (raw[0] == '/') {
        const string clean = normalize_posix_dot_segments(raw);
        return string("file://") + percent_encode_path(clean, false);
    }

    const auto scheme = extract_uri_scheme(raw);
    if (!scheme.has_value()) {
        return std::nullopt;
    }

    if (ascii_lower(*scheme) != "file") {
        return string(raw);
    }

    std::string_view rest = raw.substr(5); // after "file:"
    string authority;
    string path_part;

    if (rest.rfind("//", 0) == 0) {
        rest.remove_prefix(2);
        const std::size_t slash = rest.find('/');
        if (slash == std::string_view::npos) {
            return std::nullopt;
        }
        authority = string(rest.substr(0, slash));
        if (ascii_lower(authority) == "localhost") {
            authority.clear();
        }
        path_part = string(rest.substr(slash));
    } else if (!rest.empty() && rest[0] == '/') {
        path_part = string(rest);
    } else {
        return std::nullopt;
    }

    string decoded = percent_decode(path_part);
    if (has_control_chars(decoded)) {
        return std::nullopt;
    }
    for (char& c : decoded) {
        if (c == '\\') {
            c = '/';
        }
    }
    if (decoded.size() >= 3 && decoded[0] == '/' && is_ascii_alpha(decoded[1]) && decoded[2] == ':') {
        decoded[1] = static_cast<char>(std::toupper(static_cast<unsigned char>(decoded[1])));
    }
    const string clean = normalize_posix_dot_segments(decoded);
    return string("file://") + authority + percent_encode_path(clean, true);
}

string require_uri_or_abs_path(const Json& value, const char* field_name) {
    const string raw = require_string(value, field_name, kMaxUriBytes);
    const auto normalized = try_normalize_uri_or_abs_path(raw);
    if (!normalized.has_value()) {
        cx::fail("editor.invalid_facts", string("Invalid URI or absolute path for ") + field_name + ".");
    }
    return *normalized;
}

string canonical_uri_key(std::string_view raw) {
    const auto norm = try_normalize_uri_or_abs_path(raw);
    string s = norm.has_value() ? *norm : string(raw);
    if (s.rfind("file:///", 0) == 0 && s.size() >= 10 && is_ascii_alpha(s[8]) && s[9] == ':') {
        s[8] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[8])));
    }
    return s;
}

struct LspPos {
    std::int64_t line = 0;
    std::int64_t character = 0;
};

struct LspRange {
    LspPos start;
    LspPos end;
};

int compare_pos(const LspPos& a, const LspPos& b) {
    if (a.line != b.line) return a.line < b.line ? -1 : 1;
    if (a.character != b.character) return a.character < b.character ? -1 : 1;
    return 0;
}

LspPos parse_position(const Json& obj, const char* field_name) {
    if (!obj.is_object() || !obj.contains("line") || !obj.contains("character")) {
        cx::fail("editor.invalid_facts", string("Invalid LSP position for ") + field_name + ".");
    }
    const std::int64_t line = require_int64(obj.at("line"), "position.line");
    const std::int64_t character = require_int64(obj.at("character"), "position.character");
    if (line < 0 || character < 0 || line > kMaxPositionCoord || character > kMaxPositionCoord) {
        cx::fail("editor.invalid_facts", string("Position out of bounds for ") + field_name + ".");
    }
    return {line, character};
}

Json to_json(const LspPos& p) {
    return Json{{"line", p.line}, {"character", p.character}};
}

LspRange parse_range(const Json& obj, const char* field_name) {
    if (!obj.is_object() || !obj.contains("start") || !obj.contains("end")) {
        cx::fail("editor.invalid_facts", string("Invalid LSP range for ") + field_name + ".");
    }
    const LspPos start = parse_position(obj.at("start"), "range.start");
    const LspPos end = parse_position(obj.at("end"), "range.end");
    if (compare_pos(start, end) > 0) {
        cx::fail("editor.invalid_facts", string("Range start must not exceed end for ") + field_name + ".");
    }
    return {start, end};
}

Json to_json(const LspRange& r) {
    return Json{{"start", to_json(r.start)}, {"end", to_json(r.end)}};
}

Json normalize_location(const Json& loc, const char* field_name) {
    if (!loc.is_object() || !loc.contains("uri") || !loc.contains("range")) {
        cx::fail("editor.invalid_facts", string("Invalid Location object for ") + field_name + ".");
    }
    Json result{
        {"uri", require_uri_or_abs_path(loc.at("uri"), "location.uri")},
        {"range", to_json(parse_range(loc.at("range"), "location.range"))}
    };
    if (loc.contains("version")) result["version"] = require_int64(loc.at("version"), "location.version");
    return result;
}

Json normalize_symbol(const Json& sym) {
    if (!sym.is_object()) {
        cx::fail("editor.invalid_facts", "Symbol entry must be an object.");
    }
    if (!sym.contains("name") || !sym.contains("range")) {
        cx::fail("editor.invalid_facts", "Symbol entry requires name and range.");
    }
    const string name = require_string(sym.at("name"), "symbol.name");
    if (name.empty()) {
        cx::fail("editor.invalid_facts", "Symbol name must not be empty.");
    }

    Json out = {
        {"name", name},
        {"range", to_json(parse_range(sym.at("range"), "symbol.range"))}
    };
    if (sym.contains("identity")) {
        const auto& identity = sym.at("identity");
        if (!identity.is_object() || !identity.contains("provider") || !identity.contains("id"))
            cx::fail("editor.invalid_facts", "Symbol identity requires explicit provider and id");
        const auto provider = require_string(identity.at("provider"), "symbol.identity.provider", 256);
        const auto id = require_string(identity.at("id"), "symbol.identity.id", 4096);
        if (provider.empty() || id.empty()) cx::fail("editor.invalid_facts", "Symbol identity fields must be nonempty");
        out["identity"] = {{"provider", provider}, {"id", id}};
    }
    if (sym.contains("id")) out["id"] = require_string(sym.at("id"), "symbol.id", 4096);
    if (sym.contains("parentId")) out["parentId"] = sym.at("parentId").is_null() ? Json{} : Json(require_string(sym.at("parentId"), "symbol.parentId", 4096));
    if (sym.contains("uri")) out["uri"] = require_uri_or_abs_path(sym.at("uri"), "symbol.uri");
    if (sym.contains("version")) out["version"] = require_int64(sym.at("version"), "symbol.version");
    if (sym.contains("deprecated")) {
        if (!sym.at("deprecated").is_boolean()) cx::fail("editor.invalid_facts", "symbol.deprecated requires a boolean");
        out["deprecated"] = sym.at("deprecated");
    }
    if (sym.contains("symbolId")) {
        const auto id = require_string(sym.at("symbolId"), "symbol.symbolId", 4096);
        if (id.empty()) cx::fail("editor.invalid_facts", "symbol.symbolId must not be empty.");
        out["symbolId"] = id;
    }
    if (sym.contains("children")) {
        const auto& children = sym.at("children");
        if (!children.is_array() || children.size() > kMaxSymbolsPerDoc)
            cx::fail("editor.invalid_facts", "symbol.children must be a bounded symbol array.");
        out["children"] = Json::array();
        for (const auto& child : children) out["children"].push_back(normalize_symbol(child));
    }

    if (sym.contains("kind") && !sym.at("kind").is_null()) {
        const std::int64_t kind = require_int64(sym.at("kind"), "symbol.kind");
        if (kind < 1 || kind > 255) {
            cx::fail("editor.invalid_facts", "Symbol kind out of valid range [1, 255].");
        }
        out["kind"] = kind;
    }
    if (sym.contains("selectionRange") && !sym.at("selectionRange").is_null()) {
        out["selectionRange"] = to_json(parse_range(sym.at("selectionRange"), "symbol.selectionRange"));
    }
    if (sym.contains("detail") && !sym.at("detail").is_null()) {
        out["detail"] = require_string(sym.at("detail"), "symbol.detail");
    }
    if (sym.contains("definition") && !sym.at("definition").is_null()) {
        const Json& def = sym.at("definition");
        if (def.is_object()) {
            out["definition"] = normalize_location(def, "symbol.definition");
        } else if (def.is_array()) {
            if (def.size() > kMaxLocationsPerEntry) {
                cx::fail("editor.oversize_facts", "Symbol definition array exceeds limit.");
            }
            Json arr = Json::array();
            for (const auto& item : def) {
                arr.push_back(normalize_location(item, "symbol.definition[]"));
            }
            out["definition"] = std::move(arr);
        } else {
            cx::fail("editor.invalid_facts", "Symbol definition must be Location or Location[].");
        }
    }
    if (sym.contains("declaration") && !sym.at("declaration").is_null()) {
        const auto& declaration = sym.at("declaration");
        auto normalize_declaration = [&](const Json& item) {
            auto location = normalize_location(item, "symbol.declaration");
            if (location.contains("version") && location.at("version").get<std::int64_t>() < 0)
                cx::fail("editor.invalid_facts", "Declaration location version must be nonnegative.");
            if (item.contains("sourceText"))
                location["sourceText"] = require_string(item.at("sourceText"), "symbol.declaration.sourceText");
            return location;
        };
        if (declaration.is_object()) out["declaration"] = normalize_declaration(declaration);
        else if (declaration.is_array()) {
            if (declaration.size() > kMaxLocationsPerEntry)
                cx::fail("editor.oversize_facts", "Symbol declaration array exceeds limit.");
            out["declaration"] = Json::array();
            for (const auto& item : declaration) out["declaration"].push_back(normalize_declaration(item));
        } else cx::fail("editor.invalid_facts", "Symbol declaration must be Location or Location[].");
    }
    if (sym.contains("references") && !sym.at("references").is_null()) {
        const Json& refs = sym.at("references");
        if (!refs.is_array()) {
            cx::fail("editor.invalid_facts", "Symbol references must be an array.");
        }
        if (refs.size() > kMaxLocationsPerEntry) {
            cx::fail("editor.oversize_facts", "Symbol references array exceeds limit.");
        }
        Json arr = Json::array();
        for (const auto& item : refs) {
            arr.push_back(normalize_location(item, "symbol.references[]"));
        }
        out["references"] = std::move(arr);
    }
    if (sym.contains("hover") && !sym.at("hover").is_null()) {
        out["hover"] = require_string(sym.at("hover"), "symbol.hover");
    }
    if (sym.contains("completion") && !sym.at("completion").is_null()) {
        if (!sym.at("completion").is_object()) {
            cx::fail("editor.invalid_facts", "Symbol completion must be an object.");
        }
        out["completion"] = sym.at("completion");
    }
    if (sym.contains("signature") && !sym.at("signature").is_null()) {
        if (!sym.at("signature").is_object()) {
            cx::fail("editor.invalid_facts", "Symbol signature must be an object.");
        }
        out["signature"] = sym.at("signature");
    }
    return out;
}

Json normalize_type_entry(const Json& entry) {
    if (!entry.is_object() || !entry.contains("range")) {
        cx::fail("editor.invalid_facts", "Type entry must be an object with range.");
    }
    Json out = {
        {"range", to_json(parse_range(entry.at("range"), "types[].range"))}
    };
    for (const char* key : {"identity", "typeId", "id", "usr"}) {
        if (!entry.contains(key)) continue;
        const auto& id = entry.at(key);
        if ((id.is_string() && !id.get_ref<const string&>().empty()) || id.is_number_integer()) out[key] = id;
        else cx::fail("editor.invalid_facts", string("types[].") + key + " must be a nonempty string or integer.");
    }
    for (const char* key : {"name", "detail"})
        if (entry.contains(key)) out[key] = require_string(entry.at(key), (string("types[].") + key).c_str());
    if (entry.contains("selectionRange")) out["selectionRange"] = to_json(parse_range(entry.at("selectionRange"), "types[].selectionRange"));
    if (entry.contains("uri")) out["uri"] = require_uri_or_abs_path(entry.at("uri"), "types[].uri");
    if (entry.contains("version")) out["version"] = require_int64(entry.at("version"), "types[].version");
    if (entry.contains("deprecated")) {
        if (!entry.at("deprecated").is_boolean()) cx::fail("editor.invalid_facts", "types[].deprecated requires a boolean");
        out["deprecated"] = entry.at("deprecated");
    }
    if (entry.contains("kind")) {
        if (entry.at("kind") == "auto") out["kind"] = "auto";
        else {
            const auto kind = require_int64(entry.at("kind"), "types[].kind");
            if (kind < 1 || kind > 255) cx::fail("editor.invalid_facts", "types[].kind is outside the symbol-kind range.");
            out["kind"] = kind;
        }
    }
    if (entry.contains("type")) out["type"] = require_string(entry.at("type"), "types[].type");
    for (const char* key : {"supertypes", "superTypes", "baseTypes"}) {
        if (!entry.contains(key)) continue;
        const auto& bases = entry.at(key);
        if (!bases.is_array() || bases.size() > kMaxLocationsPerEntry)
            cx::fail("editor.invalid_facts", string("types[].") + key + " must be a bounded identity array.");
        Json refs = Json::array();
        for (const auto& base : bases) {
            if ((base.is_string() && !base.get_ref<const string&>().empty()) || base.is_number_integer()) refs.push_back(base);
            else if (base.is_object()) {
                Json ref = Json::object();
                for (const char* identity : {"identity", "typeId", "id", "usr"}) if (base.contains(identity)) {
                    const auto& id = base.at(identity);
                    if (!(id.is_number_integer() || (id.is_string() && !id.get_ref<const string&>().empty())))
                        cx::fail("editor.invalid_facts", "Base type identity must be a nonempty string or integer.");
                    ref[identity] = id;
                }
                if (ref.empty()) cx::fail("editor.invalid_facts", "Base type reference requires an explicit identity.");
                refs.push_back(std::move(ref));
            } else cx::fail("editor.invalid_facts", "Base type reference requires an explicit identity.");
        }
        out[key] = std::move(refs);
    }
    for (const char* key : {"computed", "declared", "expected", "cx"}) {
        if (entry.contains(key)) {
            const Json& val = entry.at(key);
            if (val.is_null()) {
                out[key] = nullptr;
            } else if (val.is_object()) {
                out[key] = val;
            } else {
                cx::fail("editor.invalid_facts", string("Type field ") + key + " must be object or null.");
            }
        }
    }
    return out;
}

std::optional<std::int64_t> parse_severity(const Json& val) {
    if (val.is_number_integer()) {
        const auto sev = parse_int64(val);
        if (!sev.has_value() || *sev < 1 || *sev > 4) {
            cx::fail("editor.invalid_facts", "Diagnostic severity integer must be between 1 and 4.");
        }
        return *sev;
    }
    if (val.is_string()) {
        const string low = ascii_lower(val.get_ref<const string&>());
        if (low == "error" || low == "fatal") return 1;
        if (low == "warning" || low == "warn") return 2;
        if (low == "information" || low == "info" || low == "note") return 3;
        if (low == "hint") return 4;
        cx::fail("editor.invalid_facts", "Unsupported diagnostic severity string.");
    }
    cx::fail("editor.invalid_facts", "Diagnostic severity must be integer or string.");
}

Json make_limitation(const string& code, const string& message, const std::optional<string>& uri = std::nullopt,
                     const std::optional<string>& generated_uri = std::nullopt) {
    Json lim = {{"code", code}, {"message", message}};
    if (uri.has_value() && !uri->empty()) {
        lim["uri"] = *uri;
    }
    if (generated_uri.has_value() && !generated_uri->empty()) {
        lim["generatedUri"] = *generated_uri;
    }
    return lim;
}

Json normalize_related_info_array(const Json& rel_arr) {
    if (!rel_arr.is_array()) {
        cx::fail("editor.invalid_facts", "Diagnostic relatedInformation must be an array.");
    }
    if (rel_arr.size() > kMaxRelatedInformation) {
        cx::fail("editor.oversize_facts", "Diagnostic relatedInformation exceeds limit.");
    }
    Json out = Json::array();
    for (const auto& item : rel_arr) {
        if (!item.is_object() || !item.contains("location") || !item.contains("message")) {
            cx::fail("editor.invalid_facts", "relatedInformation item requires location and message.");
        }
        out.push_back(Json{
            {"location", normalize_location(item.at("location"), "relatedInformation[].location")},
            {"message", require_string(item.at("message"), "relatedInformation[].message")}
        });
    }
    return out;
}

std::optional<string> parse_column_encoding(const Json& diag) {
    for (const char* key : {"columnEncoding", "column_encoding", "encoding"}) {
        if (diag.contains(key) && !diag.at(key).is_null()) {
            const string enc = ascii_lower(require_string(diag.at(key), key));
            if (enc == "utf-16" || enc == "utf16") {
                return string("utf-16");
            }
            if (enc == "byte" || enc == "bytes" || enc == "utf-8" || enc == "utf8") {
                return string("byte");
            }
            return string("unsupported");
        }
    }
    return std::nullopt;
}

void copy_diagnostic_metadata(const Json& src, Json& dst) {
    if (src.contains("severity") && !src.at("severity").is_null()) {
        dst["severity"] = *parse_severity(src.at("severity"));
    }
    if (src.contains("code") && !src.at("code").is_null()) {
        const Json& code = src.at("code");
        if (code.is_string()) {
            dst["code"] = require_string(code, "diagnostic.code");
        } else if (code.is_number_integer()) {
            dst["code"] = require_int64(code, "diagnostic.code");
        } else {
            cx::fail("editor.invalid_facts", "Diagnostic code must be string or integer.");
        }
    }
    if (src.contains("codeDescription") && !src.at("codeDescription").is_null()) {
        const Json& cd = src.at("codeDescription");
        if (!cd.is_object() || !cd.contains("href")) {
            cx::fail("editor.invalid_facts", "Diagnostic codeDescription must be object with href.");
        }
        dst["codeDescription"] = Json{{"href", require_string(cd.at("href"), "codeDescription.href", kMaxUriBytes)}};
    }
    if (src.contains("source") && !src.at("source").is_null()) {
        dst["source"] = require_string(src.at("source"), "diagnostic.source");
    }
    if (src.contains("tags") && !src.at("tags").is_null()) {
        const Json& tags = src.at("tags");
        if (!tags.is_array() || tags.size() > 16) {
            cx::fail("editor.invalid_facts", "Diagnostic tags must be a bounded array.");
        }
        Json out_tags = Json::array();
        for (const auto& t : tags) {
            const std::int64_t tv = require_int64(t, "diagnostic.tags[]");
            if (tv < 1 || tv > 2) {
                cx::fail("editor.invalid_facts", "Diagnostic tag must be 1 or 2.");
            }
            out_tags.push_back(tv);
        }
        dst["tags"] = std::move(out_tags);
    }
    if (src.contains("relatedInformation") && !src.at("relatedInformation").is_null()) {
        dst["relatedInformation"] = normalize_related_info_array(src.at("relatedInformation"));
    }
    if (src.contains("data") && !src.at("data").is_null()) {
        dst["data"] = src.at("data");
    }
}

enum class DiagNormStatus {
    ReadyLsp,
    PendingByte,
    Omitted
};

struct DiagNormResult {
    DiagNormStatus status = DiagNormStatus::Omitted;
    Json record;
    std::optional<Json> limitation;
};

DiagNormResult normalize_diagnostic_record(const Json& diag, const string& enclosing_uri) {
    if (!diag.is_object()) {
        cx::fail("editor.invalid_facts", "Diagnostic record must be an object.");
    }
    if (!diag.contains("message")) {
        cx::fail("editor.invalid_facts", "Diagnostic record requires message.");
    }
    const string message = require_string(diag.at("message"), "diagnostic.message");

    // Validate metadata fields upfront so wrong types always fail.
    Json base_meta = Json::object();
    copy_diagnostic_metadata(diag, base_meta);

    if (diag.contains("range") && !diag.at("range").is_null()) {
        const auto enc = parse_column_encoding(diag);
        if (enc.has_value() && *enc != "utf-16") {
            return {DiagNormStatus::Omitted, nullptr,
                    make_limitation("unsupported_range_encoding",
                                    "LSP range diagnostic supplied with non-UTF-16 encoding; omitted.",
                                    enclosing_uri)};
        }
        Json out = std::move(base_meta);
        out["range"] = to_json(parse_range(diag.at("range"), "diagnostic.range"));
        out["message"] = message;
        return {DiagNormStatus::ReadyLsp, std::move(out), std::nullopt};
    }

    const bool has_line = diag.contains("line") && !diag.at("line").is_null();
    const bool has_col = (diag.contains("column") && !diag.at("column").is_null()) ||
                         (diag.contains("col") && !diag.at("col").is_null());
    const auto enc = parse_column_encoding(diag);

    if (!has_line || !has_col) {
        return {DiagNormStatus::Omitted, nullptr,
                make_limitation("unmappable_diagnostic_position",
                                "Diagnostic omitted: requires explicit range or line/column.",
                                enclosing_uri)};
    }
    if (!enc.has_value() || *enc == "unsupported") {
        return {DiagNormStatus::Omitted, nullptr,
                make_limitation("missing_column_encoding",
                                "Diagnostic omitted: explicit UTF-16 or byte columnEncoding is required.",
                                enclosing_uri)};
    }

    bool one_based = false;
    if (diag.contains("oneBased") && !diag.at("oneBased").is_null()) {
        if (!diag.at("oneBased").is_boolean()) {
            cx::fail("editor.invalid_facts", "Diagnostic oneBased must be boolean.");
        }
        one_based = diag.at("oneBased").get<bool>();
    } else if (diag.contains("lineBase") && !diag.at("lineBase").is_null()) {
        const std::int64_t lb = require_int64(diag.at("lineBase"), "diagnostic.lineBase");
        if (lb != 0 && lb != 1) {
            cx::fail("editor.invalid_facts", "Diagnostic lineBase must be 0 or 1.");
        }
        one_based = (lb == 1);
    }

    std::int64_t line = require_int64(diag.at("line"), "diagnostic.line");
    const Json& col_val = diag.contains("column") && !diag.at("column").is_null()
                              ? diag.at("column")
                              : diag.at("col");
    std::int64_t col = require_int64(col_val, "diagnostic.column");

    std::int64_t end_line = line;
    std::int64_t end_col = col;
    const bool has_end_line = diag.contains("endLine") && !diag.at("endLine").is_null();
    const bool has_end_col = diag.contains("endColumn") && !diag.at("endColumn").is_null();
    if (has_end_line) {
        end_line = require_int64(diag.at("endLine"), "diagnostic.endLine");
    }
    if (has_end_col) {
        end_col = require_int64(diag.at("endColumn"), "diagnostic.endColumn");
    }

    if (one_based) {
        if (line < 1 || col < 1 || end_line < 1 || end_col < 1) {
            return {DiagNormStatus::Omitted, nullptr,
                    make_limitation("invalid_one_based_position",
                                    "Diagnostic omitted: 1-based line/column values must be >= 1.",
                                    enclosing_uri)};
        }
        --line;
        --col;
        --end_line;
        --end_col;
    }

    if (line < 0 || col < 0 || end_line < 0 || end_col < 0 ||
        line > kMaxPositionCoord || col > kMaxPositionCoord ||
        end_line > kMaxPositionCoord || end_col > kMaxPositionCoord ||
        end_line < line || (end_line == line && end_col < col)) {
        cx::fail("editor.invalid_facts", "Diagnostic line/column bounds are invalid.");
    }

    if (*enc == "utf-16") {
        Json out = std::move(base_meta);
        out["range"] = Json{
            {"start", Json{{"line", line}, {"character", col}}},
            {"end", Json{{"line", end_line}, {"character", end_col}}}
        };
        out["message"] = message;
        return {DiagNormStatus::ReadyLsp, std::move(out), std::nullopt};
    }

    // Byte-encoded columns require Session document text via position helpers.
    Json pending = std::move(base_meta);
    pending["line"] = line;
    pending["column"] = col;
    pending["endLine"] = end_line;
    pending["endColumn"] = end_col;
    pending["columnEncoding"] = "byte";
    pending["message"] = message;
    return {DiagNormStatus::PendingByte, std::move(pending), std::nullopt};
}

Json normalize_source_maps(const Json& input_maps) {
    if (!input_maps.is_array()) {
        cx::fail("editor.invalid_facts", "sourceMaps must be an array.");
    }
    Json out = Json::array();
    auto push_entry = [&](const string& gen_uri, const string& orig_uri, const LspRange& gen_range,
                          const LspRange& orig_range) {
        if (out.size() >= kMaxSourceMapEntries) {
            cx::fail("editor.oversize_facts", "sourceMaps exceeds maximum entry count.");
        }
        out.push_back(Json{
            {"generatedUri", gen_uri},
            {"originalUri", orig_uri},
            {"generatedRange", to_json(gen_range)},
            {"originalRange", to_json(orig_range)}
        });
    };

    for (const auto& entry : input_maps) {
        if (!entry.is_object()) {
            cx::fail("editor.invalid_facts", "sourceMaps entry must be an object.");
        }
        const Json* gen_uri_val = entry.contains("generatedUri") ? &entry.at("generatedUri")
                                  : (entry.contains("generatedFile") ? &entry.at("generatedFile") : nullptr);
        const Json* orig_uri_val = entry.contains("originalUri") ? &entry.at("originalUri")
                                   : (entry.contains("originalFile") ? &entry.at("originalFile")
                                   : (entry.contains("sourceUri") ? &entry.at("sourceUri")
                                   : (entry.contains("sourceFile") ? &entry.at("sourceFile") : nullptr)));
        if (!gen_uri_val || !orig_uri_val) {
            cx::fail("editor.invalid_facts", "sourceMaps entry requires generatedUri and originalUri.");
        }
        const string gen_uri = require_uri_or_abs_path(*gen_uri_val, "sourceMaps[].generatedUri");
        const string orig_uri = require_uri_or_abs_path(*orig_uri_val, "sourceMaps[].originalUri");

        const Json* nested = entry.contains("mappings") ? &entry.at("mappings")
                             : (entry.contains("spans") ? &entry.at("spans")
                             : (entry.contains("ranges") ? &entry.at("ranges") : nullptr));
        if (nested != nullptr) {
            if (!nested->is_array()) {
                cx::fail("editor.invalid_facts", "sourceMaps mappings/spans/ranges must be an array.");
            }
            for (const auto& pair : *nested) {
                if (!pair.is_object()) {
                    cx::fail("editor.invalid_facts", "sourceMaps mapping pair must be an object.");
                }
                const Json* gr = pair.contains("generatedRange") ? &pair.at("generatedRange")
                                 : (pair.contains("generated") ? &pair.at("generated") : nullptr);
                const Json* orng = pair.contains("originalRange") ? &pair.at("originalRange")
                                   : (pair.contains("original") ? &pair.at("original")
                                   : (pair.contains("source") ? &pair.at("source") : nullptr));
                if (!gr || !orng) {
                    cx::fail("editor.invalid_facts", "sourceMaps pair requires generatedRange and originalRange.");
                }
                push_entry(gen_uri, orig_uri, parse_range(*gr, "sourceMaps.generatedRange"),
                           parse_range(*orng, "sourceMaps.originalRange"));
            }
        } else {
            const Json* gr = entry.contains("generatedRange") ? &entry.at("generatedRange")
                             : (entry.contains("generated") ? &entry.at("generated") : nullptr);
            const Json* orng = entry.contains("originalRange") ? &entry.at("originalRange")
                               : (entry.contains("original") ? &entry.at("original")
                               : (entry.contains("source") ? &entry.at("source") : nullptr));
            if (!gr || !orng) {
                cx::fail("editor.invalid_facts", "sourceMaps entry requires generatedRange and originalRange.");
            }
            push_entry(gen_uri, orig_uri, parse_range(*gr, "sourceMaps.generatedRange"),
                       parse_range(*orng, "sourceMaps.originalRange"));
        }
    }
    return out;
}

Json make_empty_doc() {
    return Json{
        {"symbols", Json::array()},
        {"diagnostics", Json::array()},
        {"types", Json::array()},
        {"imports", Json::array()}
    };
}

const Json* find_by_uri(const Json& obj, const string& uri, string* matched_key = nullptr) {
    if (!obj.is_object()) {
        return nullptr;
    }
    if (auto it = obj.find(uri); it != obj.end()) {
        if (matched_key) *matched_key = it.key();
        return &it.value();
    }
    const string target_key = canonical_uri_key(uri);
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (canonical_uri_key(it.key()) == target_key) {
            if (matched_key) *matched_key = it.key();
            return &it.value();
        }
    }
    return nullptr;
}

std::optional<LspPos> convert_byte_pos_to_utf16(const string& text, std::int64_t line, std::int64_t col_byte) {
    if (line < 0 || col_byte < 0) {
        return std::nullopt;
    }
    std::int64_t cur_line = 0;
    std::size_t idx = 0;
    while (cur_line < line && idx < text.size()) {
        if (text[idx] == '\n') {
            ++cur_line;
        }
        ++idx;
    }
    if (cur_line != line) {
        return std::nullopt;
    }
    const std::size_t line_start_scan = idx;
    std::size_t line_end_scan = line_start_scan;
    while (line_end_scan < text.size() && text[line_end_scan] != '\n') {
        ++line_end_scan;
    }
    if (line_end_scan > line_start_scan && text[line_end_scan - 1] == '\r') {
        --line_end_scan;
    }
    const std::size_t line_bytes = line_end_scan - line_start_scan;
    if (static_cast<std::uint64_t>(col_byte) > static_cast<std::uint64_t>(line_bytes)) {
        return std::nullopt;
    }

    try {
        const std::size_t helper_start = position_offset(text, Json{{"line", line}, {"character", 0}});
        if (helper_start > line_end_scan) {
            return std::nullopt;
        }
        const std::size_t target_offset = helper_start + static_cast<std::size_t>(col_byte);
        if (target_offset > line_end_scan) {
            return std::nullopt;
        }
        const Json pos = offset_position(text, target_offset);
        if (!pos.is_object() || !pos.contains("line") || !pos.contains("character")) {
            return std::nullopt;
        }
        const auto res_line = parse_int64(pos.at("line"));
        const auto res_char = parse_int64(pos.at("character"));
        if (!res_line.has_value() || !res_char.has_value() || *res_line < 0 || *res_char < 0) {
            return std::nullopt;
        }
        return LspPos{*res_line, *res_char};
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<Json> resolve_pending_byte_diagnostic(const Json& pending, const string& text) {
    if (!pending.is_object() || !pending.contains("line") || !pending.contains("column") ||
        !pending.contains("endLine") || !pending.contains("endColumn") || !pending.contains("message")) {
        return std::nullopt;
    }
    const auto l0 = parse_int64(pending.at("line"));
    const auto c0 = parse_int64(pending.at("column"));
    const auto l1 = parse_int64(pending.at("endLine"));
    const auto c1 = parse_int64(pending.at("endColumn"));
    if (!l0 || !c0 || !l1 || !c1) {
        return std::nullopt;
    }
    const auto start = convert_byte_pos_to_utf16(text, *l0, *c0);
    const auto end = convert_byte_pos_to_utf16(text, *l1, *c1);
    if (!start.has_value() || !end.has_value() || compare_pos(*start, *end) > 0) {
        return std::nullopt;
    }

    Json out = pending;
    out.erase("line");
    out.erase("column");
    out.erase("endLine");
    out.erase("endColumn");
    out.erase("columnEncoding");
    out["range"] = to_json(LspRange{*start, *end});
    return out;
}

bool is_doc_stale(const Session& session, const string& uri, const Json* facts_doc) {
    const Json* session_doc = find_by_uri(session.documents, uri);
    if (session_doc != nullptr && session_doc->is_object()) {
        const bool exact_current = facts_doc && facts_doc->is_object() && facts_doc->contains("sourceText") &&
            facts_doc->contains("version") && session_doc->contains("text") && session_doc->contains("version") &&
            facts_doc->at("sourceText")==session_doc->at("text") && facts_doc->at("version")==session_doc->at("version");
        if ((session_doc->value("stale", false) || session_doc->value("dirty", false)) && !exact_current) {
            return true;
        }
        if (facts_doc != nullptr && facts_doc->is_object() && facts_doc->contains("version") &&
            !facts_doc->at("version").is_null() && session_doc->contains("version") &&
            !session_doc->at("version").is_null()) {
            const auto fv = parse_int64(facts_doc->at("version"));
            const auto sv = parse_int64(session_doc->at("version"));
            if (fv.has_value() && sv.has_value() && *fv != *sv) {
                return true;
            }
        }
    }
    if (facts_doc != nullptr && facts_doc->is_object() && facts_doc->value("stale", false)) {
        return true;
    }
    return false;
}

void collect_doc_diagnostics(const Session& session, const string& doc_uri, const Json& facts_doc,
                             std::vector<Json>& out_diags, std::vector<Json>& limitations) {
    if (facts_doc.contains("diagnostics") && facts_doc.at("diagnostics").is_array()) {
        for (const auto& d : facts_doc.at("diagnostics")) {
            if (d.is_object() && d.contains("range") && d.contains("message") && editor_lint_diagnostic_selected(session.configuration,d)) {
                out_diags.push_back(d);
            }
        }
    }
    if (facts_doc.contains("pendingDiagnostics") && facts_doc.at("pendingDiagnostics").is_array()) {
        const auto& pending = facts_doc.at("pendingDiagnostics");
        if (!pending.empty()) {
            const Json* session_doc = find_by_uri(session.documents, doc_uri);
            const string* doc_text = nullptr;
            if (session_doc != nullptr && session_doc->is_object() && session_doc->contains("text") &&
                session_doc->at("text").is_string()) {
                doc_text = &session_doc->at("text").get_ref<const string&>();
            }
            for (const auto& p : pending) {
                if (doc_text == nullptr) {
                    limitations.push_back(make_limitation(
                        "missing_document_text",
                        "Byte-encoded diagnostic omitted because matching Session document text is unavailable.",
                        doc_uri));
                    continue;
                }
                auto resolved = resolve_pending_byte_diagnostic(p, *doc_text);
                if (!resolved.has_value()) {
                    limitations.push_back(make_limitation(
                        "unmappable_byte_position",
                        "Byte-encoded diagnostic omitted because position could not be mapped in Session document text.",
                        doc_uri));
                    continue;
                }
                if(editor_lint_diagnostic_selected(session.configuration,*resolved)) out_diags.push_back(std::move(*resolved));
            }
        }
    }
}

void update_session_diagnostic_limitations(Session& session, const string& uri, const std::vector<Json>& new_lims) {
    if (!session.facts.is_object()) {
        return;
    }
    Json preserved = Json::array();
    const string target_key = canonical_uri_key(uri);
    if (session.facts.contains("limitations") && session.facts.at("limitations").is_array()) {
        for (const auto& item : session.facts.at("limitations")) {
            if (!item.is_object()) {
                continue;
            }
            const bool is_notif_phase = item.value("phase", string{}) == "diagnostic_notifications";
            const bool same_uri = item.contains("uri") && item.at("uri").is_string() &&
                                  canonical_uri_key(item.at("uri").get_ref<const string&>()) == target_key;
            if (is_notif_phase && same_uri) {
                continue;
            }
            preserved.push_back(item);
        }
    }
    for (Json lim : new_lims) {
        lim["phase"] = "diagnostic_notifications";
        preserved.push_back(std::move(lim));
    }
    if (!preserved.empty()) {
        session.facts["limitations"] = std::move(preserved);
    } else {
        session.facts.erase("limitations");
    }
}

} // namespace

Json normalize_facts(const Json& input) {
    std::size_t node_count = 0;
    validate_json_complexity(input, 0, node_count);

    if (!input.is_object()) {
        cx::fail("editor.invalid_facts", "Facts input must be a JSON object.");
    }
    if (!input.contains("format")) {
        cx::fail("editor.invalid_facts", "Facts input missing required format field.");
    }
    const string format = require_string(input.at("format"), "format");
    if (format == "cx-python-type-records/1") return normalize_facts(python_type_record_facts(input));
    if (format != "cx-editor-facts/1") {
        cx::fail("editor.invalid_facts", "Unsupported facts format; expected cx-editor-facts/1.");
    }
    if (!input.contains("provider")) {
        cx::fail("editor.invalid_facts", "Facts input missing required provider field.");
    }
    const string provider = require_string(input.at("provider"), "provider");
    if (provider.empty()) {
        cx::fail("editor.invalid_facts", "Facts provider must not be empty.");
    }

    Json normalized = {
        {"format", "cx-editor-facts/1"},
        {"provider", provider},
        {"documents", Json::object()}
    };
    if (input.contains("snapshot")) {
        const auto snapshot = require_int64(input.at("snapshot"), "snapshot");
        if (snapshot < 0) cx::fail("editor.invalid_facts", "snapshot must be nonnegative.");
        normalized["snapshot"] = snapshot;
    }

    if (input.contains("implementationNavigation")) {
        const auto& navigation = input.at("implementationNavigation");
        if(!navigation.is_object() || !navigation.contains("snapshot") || !navigation.contains("documents") ||
           !navigation["documents"].is_object())
            cx::fail("editor.invalid_facts","Implementation navigation requires a document binding and snapshot.");
        const auto snapshot=require_int64(navigation["snapshot"],"implementationNavigation.snapshot");
        if(snapshot<0 || (normalized.contains("snapshot") && normalized["snapshot"]!=snapshot))
            cx::fail("editor.invalid_facts","Implementation navigation snapshot differs from its provider.");
        for(const char* field:{"occurrences","targets","relations"})
            if(!navigation.contains(field)||!navigation[field].is_array()||navigation[field].size()>kMaxSourceMapEntries)
                cx::fail("editor.invalid_facts","Implementation navigation requires bounded arrays.");
        if(!normalized.contains("snapshot"))normalized["snapshot"]=snapshot;
        normalized["implementationNavigation"]=navigation;
    }
    if(input.contains("workspaceCompletions")){
        const auto& rows=input["workspaceCompletions"];
        if(!rows.is_array()||rows.size()>kMaxSourceMapEntries)
            cx::fail("editor.invalid_facts","workspaceCompletions requires a bounded array.");
        normalized["workspaceCompletions"]=rows;
    }
    if (input.contains("dependencyGraph")) {
        if (!input.at("dependencyGraph").is_array() || input.at("dependencyGraph").size() > kMaxSourceMapEntries)
            cx::fail("editor.invalid_facts", "dependencyGraph requires a bounded array");
        normalized["dependencyGraph"] = input.at("dependencyGraph");
    }
    for (const char* field : {"nativeFacts", "nativeModuleReport"}) if (input.contains(field)) {
        if (!input.at(field).is_object()) cx::fail("editor.invalid_facts", string(field) + " requires an explicit provider object");
        normalized[field] = input.at(field);
    }
    if (input.contains("language") && !input.at("language").is_null()) {
        const string lang = require_string(input.at("language"), "language");
        if (lang != "cpp" && lang != "cpp2" && lang != "python") {
            cx::fail("editor.invalid_facts", "Top-level language must be cpp, cpp2, or python.");
        }
        normalized["language"] = lang;
    }

    Json limitations = Json::array();
    if (input.contains("limitations") && !input.at("limitations").is_null()) {
        if (!input.at("limitations").is_array()) {
            cx::fail("editor.invalid_facts", "limitations must be an array.");
        }
        for (const auto& lim : input.at("limitations")) {
            if (!lim.is_object()) {
                cx::fail("editor.invalid_facts", "limitations entry must be an object.");
            }
            limitations.push_back(lim);
        }
    }

    const bool has_documents = input.contains("documents");
    const bool has_top_diagnostics = input.contains("diagnostics") && input.at("diagnostics").is_array();
    if (!has_documents && !has_top_diagnostics) {
        cx::fail("editor.invalid_facts", "Facts input requires documents object.");
    }

    Json& out_docs = normalized["documents"];
    if (has_documents) {
        const Json& in_docs = input.at("documents");
        if (!in_docs.is_object()) {
            cx::fail("editor.invalid_facts", "documents must be an object.");
        }
        if (in_docs.size() > kMaxDocuments) {
            cx::fail("editor.oversize_facts", "documents count exceeds maximum limit.");
        }

        for (auto it = in_docs.begin(); it != in_docs.end(); ++it) {
            const string doc_uri = require_uri_or_abs_path(Json(it.key()), "documents key");
            const Json& in_doc = it.value();
            if (!in_doc.is_object()) {
                cx::fail("editor.invalid_facts", "Document facts entry must be an object.");
            }

            Json out_doc = make_empty_doc();
            if (out_docs.contains(doc_uri)) {
                if (in_doc.contains("pythonTypeRecords") || out_docs.at(doc_uri).contains("pythonTypeRecords"))
                    cx::fail("editor.invalid_facts", "URI aliases cannot merge independent Python type record tables.");
                if (in_doc.contains("semantic") || out_docs.at(doc_uri).contains("semantic"))
                    cx::fail("editor.invalid_facts", "URI aliases cannot merge explicit semantic token observations.");
                out_doc = out_docs.at(doc_uri);
            }

            if (in_doc.contains("version") && !in_doc.at("version").is_null()) {
                out_doc["version"] = require_int64(in_doc.at("version"), "document.version");
            }
            if (in_doc.contains("sourceText")) out_doc["sourceText"] = require_string(in_doc.at("sourceText"), "document.sourceText");
            if (in_doc.contains("semanticCoverage")) {
                if (in_doc.at("semanticCoverage") != "partial" || !in_doc.contains("semantic"))
                    cx::fail("editor.invalid_facts", "Explicit semanticCoverage must be partial and accompany observations.");
                out_doc["semanticCoverage"] = "partial";
            }
            if (in_doc.contains("semantic")) {
                const auto& rows = in_doc.at("semantic");
                if (!rows.is_array() || rows.size() > kMaxSemanticTokensPerDoc ||
                    !out_doc.contains("sourceText") || !out_doc.contains("version") ||
                    out_doc.at("version").get<std::int64_t>() < 0)
                    cx::fail("editor.invalid_facts", "Semantic token observations require a bounded array, sourceText and version.");
                out_doc["semantic"] = Json::array();
                const auto& text = out_doc.at("sourceText").get_ref<const string&>();
                for (const auto& row : rows) {
                    if (!row.is_object() || !row.contains("range") || !row.contains("type") || !row.contains("modifiers"))
                        cx::fail("editor.invalid_facts", "Semantic token observations require range, type and modifiers.");
                    const auto type = require_int64(row.at("type"), "semantic[].type");
                    const auto modifiers = require_int64(row.at("modifiers"), "semantic[].modifiers");
                    // The current CXLSP legend advertises 12 token types and
                    // three modifier bits. Never reinterpret an unknown index.
                    if (type < 0 || type >= 12 || modifiers < 0 || modifiers > 7)
                        cx::fail("editor.invalid_facts", "Semantic token observation is outside the CXLSP legend.");
                    auto range = to_json(parse_range(row.at("range"), "semantic[].range"));
                    bool exact = false;
                    try { exact = position_offset(text, range.at("start")) < position_offset(text, range.at("end")); }
                    catch (const std::exception&) {}
                    if (!exact) cx::fail("editor.invalid_facts", "Semantic token range is not a nonempty source span.");
                    out_doc["semantic"].push_back({{"range", std::move(range)}, {"type", type}, {"modifiers", modifiers}});
                }
            }
            if (in_doc.contains("unresolvedSymbols")) {
                const auto& entries = in_doc.at("unresolvedSymbols");
                if (!entries.is_array() || entries.size() > kMaxSymbolsPerDoc) cx::fail("editor.invalid_facts", "unresolvedSymbols requires a bounded array");
                out_doc["unresolvedSymbols"] = Json::array();
                for (const auto& entry : entries) {
                    if (!entry.is_object() || !entry.contains("range") || !entry.contains("origin") || !entry.at("origin").is_object())
                        cx::fail("editor.invalid_facts", "unresolved symbol requires its exact range and explicit origin");
                    auto observation = entry; observation["range"] = to_json(parse_range(entry.at("range"), "unresolvedSymbols[].range"));
                    out_doc["unresolvedSymbols"].push_back(std::move(observation));
                }
            }
            if (in_doc.contains("pythonTypeRecords")) {
                const auto language = in_doc.value("language", normalized.value("language", string{}));
                if (language != "python" || !in_doc.contains("sourceText") || !in_doc.contains("version"))
                    cx::fail("editor.invalid_facts", "Python type records require language python, version and exact sourceText.");
                out_doc["pythonTypeRecords"] = normalize_python_type_records(in_doc.at("pythonTypeRecords"));
            }
            if (in_doc.contains("links")) {
                const auto& links = in_doc.at("links");
                if (!links.is_array() || links.size() > kMaxImportsPerDoc) cx::fail("editor.invalid_facts", "document.links must be a bounded link array.");
                out_doc["links"] = Json::array();
                for (const auto& link : links) {
                    if (!link.is_object() || !link.contains("range")) cx::fail("editor.invalid_facts", "Document link requires an exact range.");
                    Json item{{"range", to_json(parse_range(link.at("range"), "links[].range"))}};
                    for (const char* field : {"target", "targetKey", "tooltip"}) if (link.contains(field))
                        item[field] = require_string(link.at(field), (string("links[].") + field).c_str(), kMaxUriBytes);
                    out_doc["links"].push_back(std::move(item));
                }
            }
            if (in_doc.contains("linkTargets")) {
                const auto& targets = in_doc.at("linkTargets");
                if (!targets.is_object() || targets.size() > kMaxImportsPerDoc) cx::fail("editor.invalid_facts", "document.linkTargets must be a bounded target object.");
                out_doc["linkTargets"] = Json::object();
                for (const auto& [key, value] : targets.items()) {
                    if (key.empty()) cx::fail("editor.invalid_facts", "Link target keys must not be empty.");
                    out_doc["linkTargets"][key] = require_string(value, "linkTargets[]", kMaxUriBytes);
                }
            }
            if (in_doc.contains("snapshot")) {
                const auto snapshot = require_int64(in_doc.at("snapshot"), "document.snapshot");
                if (snapshot < 0) cx::fail("editor.invalid_facts", "document.snapshot must be nonnegative.");
                out_doc["snapshot"] = snapshot;
            }
            if (in_doc.contains("calls")) {
                const auto& calls = in_doc.at("calls");
                if (!calls.is_array() || calls.size() > kMaxSourceMapEntries)
                    cx::fail("editor.invalid_facts", "document.calls must be a bounded call-edge array.");
                out_doc["calls"] = Json::array();
                for (const auto& call : calls) {
                    if (!call.is_object()) cx::fail("editor.invalid_facts", "Call facts must be objects.");
                    Json normalized_call = Json::object();
                    if (call.contains("callerId") || call.contains("calleeId")) {
                        if (!call.contains("callerId") || !call.contains("calleeId") || !call.contains("range"))
                            cx::fail("editor.invalid_facts", "Resolved call edge requires callerId, calleeId and its exact range.");
                        const auto caller = require_string(call.at("callerId"), "calls[].callerId", 4096);
                        const auto callee = require_string(call.at("calleeId"), "calls[].calleeId", 4096);
                        if (caller.empty() || callee.empty()) cx::fail("editor.invalid_facts", "Call edge IDs must not be empty.");
                        normalized_call["callerId"] = caller; normalized_call["calleeId"] = callee;
                    } else if (!call.contains("arguments")) cx::fail("editor.invalid_facts", "Call facts require resolved IDs or explicit argument facts.");
                    if (call.contains("range")) normalized_call["range"] = to_json(parse_range(call.at("range"), "calls[].range"));
                    if (call.contains("parameters")) {
                        if (!call.at("parameters").is_array() || call.at("parameters").size() > kMaxLocationsPerEntry)
                            cx::fail("editor.invalid_facts", "Call parameters must be a bounded array.");
                        normalized_call["parameters"] = Json::array();
                        for (const auto& parameter : call.at("parameters")) {
                            if (!parameter.is_object() || !parameter.contains("name")) cx::fail("editor.invalid_facts", "Call parameter requires a name.");
                            normalized_call["parameters"].push_back({{"name", require_string(parameter.at("name"), "calls[].parameters[].name", 4096)}});
                        }
                    }
                    if (call.contains("arguments")) {
                        if (!call.at("arguments").is_array() || call.at("arguments").size() > kMaxLocationsPerEntry)
                            cx::fail("editor.invalid_facts", "Call arguments must be a bounded array.");
                        normalized_call["arguments"] = Json::array();
                        for (const auto& argument : call.at("arguments")) {
                            if (!argument.is_object() || !argument.contains("range")) cx::fail("editor.invalid_facts", "Call argument requires an exact range.");
                            Json item{{"range", to_json(parse_range(argument.at("range"), "calls[].arguments[].range"))}};
                            if (argument.contains("parameterName")) item["parameterName"] = require_string(argument.at("parameterName"), "calls[].arguments[].parameterName", 4096);
                            if (argument.contains("parameterIndex")) {
                                const auto index = require_int64(argument.at("parameterIndex"), "calls[].arguments[].parameterIndex");
                                if (index < 0) cx::fail("editor.invalid_facts", "Call parameter index must be nonnegative.");
                                item["parameterIndex"] = index;
                            }
                            normalized_call["arguments"].push_back(std::move(item));
                        }
                    }
                    out_doc["calls"].push_back(std::move(normalized_call));
                }
            }
            if (in_doc.contains("autoTypes")) {
                const auto& types = in_doc.at("autoTypes");
                if (!types.is_array() || types.size() > kMaxTypesPerDoc) cx::fail("editor.invalid_facts", "document.autoTypes must be a bounded array.");
                out_doc["autoTypes"] = Json::array();
                for (const auto& type : types) {
                    if (!type.is_object() || !type.contains("range") || !type.contains("type")) cx::fail("editor.invalid_facts", "auto type requires exact range and type text.");
                    Json row{{"range", to_json(parse_range(type.at("range"), "autoTypes[].range"))},
                        {"type", require_string(type.at("type"), "autoTypes[].type")}};
                    if (type.contains("inlayPoint")) {
                        if (!type.at("inlayPoint").is_boolean())
                            cx::fail("editor.invalid_facts", "autoTypes[].inlayPoint must be boolean.");
                        if (type.at("inlayPoint") == true) {
                            if (row.at("range").at("start") != row.at("range").at("end") ||
                                !out_doc.contains("sourceText") || !out_doc.contains("version"))
                                cx::fail("editor.invalid_facts", "Explicit inlay point requires point-only range and current source binding.");
                            row["inlayPoint"] = true;
                        }
                    }
                    out_doc["autoTypes"].push_back(std::move(row));
                }
            }
            for (const char* field : {"nodes", "declarations", "nativeContexts"}) if (in_doc.contains(field)) {
                const auto& entries = in_doc.at(field);
                if (!entries.is_array() || entries.size() > kMaxTypesPerDoc) cx::fail("editor.invalid_facts", string("document.") + field + " must be a bounded array.");
                out_doc[field] = Json::array();
                for (const auto& entry : entries) {
                    if (!entry.is_object() || !entry.contains("range")) cx::fail("editor.invalid_facts", string(field) + " entry requires exact range.");
                    Json item = entry;
                    item["range"] = to_json(parse_range(entry.at("range"), (string(field) + "[].range").c_str()));
                    for (const char* key : {"computedType", "declaredType", "expectedType"})
                        if (item.contains(key) && !(item[key].is_null() || item[key].is_string() || item[key].is_object()))
                            cx::fail("editor.invalid_facts", string(field) + "[]." + key + " requires an owning type description.");
                    out_doc[field].push_back(std::move(item));
                }
            }
            if (in_doc.contains("language") && !in_doc.at("language").is_null()) {
                const string lang = require_string(in_doc.at("language"), "document.language");
                if (lang.empty()) {
                    cx::fail("editor.invalid_facts", "document.language must not be empty.");
                }
                out_doc["language"] = lang;
            } else if (in_doc.contains("languageId") && !in_doc.at("languageId").is_null()) {
                const string lang = require_string(in_doc.at("languageId"), "document.languageId");
                if (lang.empty()) {
                    cx::fail("editor.invalid_facts", "document.languageId must not be empty.");
                }
                out_doc["language"] = lang;
            }

            if (in_doc.contains("symbols") && !in_doc.at("symbols").is_null()) {
                const Json& syms = in_doc.at("symbols");
                if (!syms.is_array()) {
                    cx::fail("editor.invalid_facts", "document.symbols must be an array.");
                }
                if (out_doc["symbols"].size() + syms.size() > kMaxSymbolsPerDoc) {
                    cx::fail("editor.oversize_facts", "document.symbols exceeds maximum limit.");
                }
                for (const auto& s : syms) {
                    out_doc["symbols"].push_back(normalize_symbol(s));
                }
            }

            if (in_doc.contains("diagnostics") && !in_doc.at("diagnostics").is_null()) {
                const Json& diags = in_doc.at("diagnostics");
                if (!diags.is_array()) {
                    cx::fail("editor.invalid_facts", "document.diagnostics must be an array.");
                }
                if (diags.size() > kMaxDiagnosticsPerDoc) {
                    cx::fail("editor.oversize_facts", "document.diagnostics exceeds maximum limit.");
                }
                for (const auto& d : diags) {
                    auto res = normalize_diagnostic_record(d, doc_uri);
                    if (res.status == DiagNormStatus::ReadyLsp) {
                        if (out_doc["diagnostics"].size() >= kMaxDiagnosticsPerDoc) {
                            cx::fail("editor.oversize_facts", "document.diagnostics exceeds maximum limit.");
                        }
                        out_doc["diagnostics"].push_back(std::move(res.record));
                    } else if (res.status == DiagNormStatus::PendingByte) {
                        if (!out_doc.contains("pendingDiagnostics")) {
                            out_doc["pendingDiagnostics"] = Json::array();
                        }
                        if (out_doc["pendingDiagnostics"].size() >= kMaxDiagnosticsPerDoc) {
                            cx::fail("editor.oversize_facts", "document.pendingDiagnostics exceeds maximum limit.");
                        }
                        out_doc["pendingDiagnostics"].push_back(std::move(res.record));
                    } else if (res.limitation.has_value()) {
                        limitations.push_back(std::move(*res.limitation));
                    }
                }
            }

            if (in_doc.contains("types") && !in_doc.at("types").is_null()) {
                const Json& types = in_doc.at("types");
                if (!types.is_array()) {
                    cx::fail("editor.invalid_facts", "document.types must be an array.");
                }
                if (out_doc["types"].size() + types.size() > kMaxTypesPerDoc) {
                    cx::fail("editor.oversize_facts", "document.types exceeds maximum limit.");
                }
                for (const auto& t : types) {
                    out_doc["types"].push_back(normalize_type_entry(t));
                }
            }

            if (in_doc.contains("completions") && !in_doc.at("completions").is_null()) {
                const auto& completions = in_doc.at("completions");
                const bool valid_array = completions.is_array() && completions.size() <= kMaxSymbolsPerDoc;
                const bool valid_list = completions.is_object() && completions.contains("items") &&
                    completions.at("items").is_array() && completions.at("items").size() <= kMaxSymbolsPerDoc;
                const bool valid_item = completions.is_object() && !completions.contains("items") &&
                    completions.contains("label") && completions.at("label").is_string();
                if (!valid_array && !valid_list && !valid_item)
                    cx::fail("editor.invalid_facts", "document.completions requires a bounded completion collection.");
                out_doc["completions"] = completions;
            }

            if (in_doc.contains("imports") && !in_doc.at("imports").is_null()) {
                const Json& imps = in_doc.at("imports");
                if (!imps.is_array()) {
                    cx::fail("editor.invalid_facts", "document.imports must be an array.");
                }
                if (out_doc["imports"].size() + imps.size() > kMaxImportsPerDoc) {
                    cx::fail("editor.oversize_facts", "document.imports exceeds maximum limit.");
                }
                for (const auto& imp : imps) {
                    if (imp.is_string()) {
                        out_doc["imports"].push_back(require_string(imp, "document.imports[]"));
                    } else if (imp.is_object()) {
                        Json norm_imp = imp;
                        if (norm_imp.contains("uri") && !norm_imp.at("uri").is_null()) {
                            norm_imp["uri"] = require_uri_or_abs_path(norm_imp.at("uri"), "imports[].uri");
                        }
                        if (norm_imp.contains("resolvedUri") && !norm_imp.at("resolvedUri").is_null()) {
                            norm_imp["resolvedUri"] =
                                require_uri_or_abs_path(norm_imp.at("resolvedUri"), "imports[].resolvedUri");
                        }
                        out_doc["imports"].push_back(std::move(norm_imp));
                    } else {
                        cx::fail("editor.invalid_facts", "document.imports entry must be string or object.");
                    }
                }
            }

            out_docs[doc_uri] = std::move(out_doc);
        }
    }

    if (input.contains("diagnostics") && !input.at("diagnostics").is_null()) {
        const Json& top_diags = input.at("diagnostics");
        if (!top_diags.is_array()) {
            cx::fail("editor.invalid_facts", "Top-level diagnostics must be an array.");
        }
        if (top_diags.size() > kMaxDiagnosticsPerDoc * 8) {
            cx::fail("editor.oversize_facts", "Top-level diagnostics array exceeds limit.");
        }
        for (const auto& d : top_diags) {
            if (!d.is_object()) {
                cx::fail("editor.invalid_facts", "Diagnostic record must be an object.");
            }
            const Json* file_val = d.contains("uri") ? &d.at("uri")
                                   : (d.contains("file") ? &d.at("file")
                                   : (d.contains("path") ? &d.at("path") : nullptr));
            if (file_val == nullptr || file_val->is_null()) {
                limitations.push_back(make_limitation(
                    "missing_diagnostic_file",
                    "Top-level diagnostic omitted: requires file or uri."));
                continue;
            }
            const string raw_file = require_string(*file_val, "diagnostic.file", kMaxUriBytes);
            const auto resolved_uri = try_normalize_uri_or_abs_path(raw_file);
            if (!resolved_uri.has_value()) {
                limitations.push_back(make_limitation(
                    "unmappable_diagnostic_file",
                    "Top-level diagnostic omitted: file must be a valid URI or absolute path."));
                continue;
            }
            if (!out_docs.contains(*resolved_uri)) {
                if (out_docs.size() >= kMaxDocuments) {
                    cx::fail("editor.oversize_facts", "documents count exceeds maximum limit.");
                }
                out_docs[*resolved_uri] = make_empty_doc();
            }
            Json& doc_entry = out_docs[*resolved_uri];
            auto res = normalize_diagnostic_record(d, *resolved_uri);
            if (res.status == DiagNormStatus::ReadyLsp) {
                if (doc_entry["diagnostics"].size() >= kMaxDiagnosticsPerDoc) {
                    cx::fail("editor.oversize_facts", "document.diagnostics exceeds maximum limit.");
                }
                doc_entry["diagnostics"].push_back(std::move(res.record));
            } else if (res.status == DiagNormStatus::PendingByte) {
                if (!doc_entry.contains("pendingDiagnostics")) {
                    doc_entry["pendingDiagnostics"] = Json::array();
                }
                if (doc_entry["pendingDiagnostics"].size() >= kMaxDiagnosticsPerDoc) {
                    cx::fail("editor.oversize_facts", "document.pendingDiagnostics exceeds maximum limit.");
                }
                doc_entry["pendingDiagnostics"].push_back(std::move(res.record));
            } else if (res.limitation.has_value()) {
                limitations.push_back(std::move(*res.limitation));
            }
        }
    }

    if (input.contains("pythonSearchPaths") && !input.at("pythonSearchPaths").is_null()) {
        const Json& psp = input.at("pythonSearchPaths");
        if (!psp.is_object()) {
            cx::fail("editor.invalid_facts", "pythonSearchPaths must be an object.");
        }
        if (psp.size() > kMaxDocuments) {
            cx::fail("editor.oversize_facts", "pythonSearchPaths exceeds maximum key limit.");
        }
        Json norm_psp = Json::object();
        for (auto it = psp.begin(); it != psp.end(); ++it) {
            const string root_uri = require_uri_or_abs_path(Json(it.key()), "pythonSearchPaths key");
            if (!it.value().is_array()) {
                cx::fail("editor.invalid_facts", "pythonSearchPaths value must be an array.");
            }
            if (it.value().size() > kMaxSearchPathsPerUri) {
                cx::fail("editor.oversize_facts", "pythonSearchPaths entry exceeds maximum list size.");
            }
            Json paths = Json::array();
            for (const auto& p : it.value()) {
                paths.push_back(require_uri_or_abs_path(p, "pythonSearchPaths[]"));
            }
            norm_psp[root_uri] = std::move(paths);
        }
        normalized["pythonSearchPaths"] = std::move(norm_psp);
    }

    if (input.contains("imports") && !input.at("imports").is_null()) {
        const Json& imps = input.at("imports");
        if (!imps.is_object()) {
            cx::fail("editor.invalid_facts", "Top-level imports must be an object.");
        }
        if (imps.size() > kMaxDocuments) {
            cx::fail("editor.oversize_facts", "Top-level imports exceeds maximum key limit.");
        }
        Json norm_imps = Json::object();
        for (auto it = imps.begin(); it != imps.end(); ++it) {
            const string doc_uri = require_uri_or_abs_path(Json(it.key()), "imports key");
            if (!it.value().is_object()) {
                cx::fail("editor.invalid_facts", "imports[URI] must be an object.");
            }
            if (it.value().size() > kMaxImportsPerDoc) {
                cx::fail("editor.oversize_facts", "imports[URI] exceeds maximum entry limit.");
            }
            Json mod_map = Json::object();
            for (auto mit = it.value().begin(); mit != it.value().end(); ++mit) {
                if (mit.key().empty()) {
                    cx::fail("editor.invalid_facts", "imports module name must not be empty.");
                }
                if (mit.value().is_null()) {
                    mod_map[mit.key()] = nullptr;
                } else {
                    mod_map[mit.key()] = require_uri_or_abs_path(mit.value(), "imports resolved URI");
                }
            }
            norm_imps[doc_uri] = std::move(mod_map);
        }
        normalized["imports"] = std::move(norm_imps);
    }

    if (input.contains("sourceMaps") && !input.at("sourceMaps").is_null()) {
        normalized["sourceMaps"] = normalize_source_maps(input.at("sourceMaps"));
    }

    if (!limitations.empty()) {
        normalized["limitations"] = std::move(limitations);
    }
    return normalized;
}

Json diagnostic_notifications(Session& session, const string& uri) {
    if (uri.empty()) {
        return Json::array();
    }

    Json params = {{"uri", uri}, {"diagnostics", Json::array()}};
    const Json* session_doc = find_by_uri(session.documents, uri);
    if (session_doc != nullptr && session_doc->is_object() && session_doc->contains("version") &&
        !session_doc->at("version").is_null()) {
        if (const auto v = parse_int64(session_doc->at("version"))) {
            params["version"] = *v;
        }
    }

    auto make_notif = [](Json p) {
        return Json{
            {"jsonrpc", "2.0"},
            {"method", "textDocument/publishDiagnostics"},
            {"params", std::move(p)}
        };
    };

    if (!session.facts.is_object() || !session.facts.contains("documents") ||
        !session.facts.at("documents").is_object()) {
        update_session_diagnostic_limitations(session, uri, {});
        return Json::array({make_notif(std::move(params))});
    }

    const Json& fact_docs = session.facts.at("documents");
    string matched_fact_uri;
    const Json* direct_facts_doc = find_by_uri(fact_docs, uri, &matched_fact_uri);

    // Clear immediately when the explicit document is stale relative to facts.
    if (is_doc_stale(session, uri, direct_facts_doc)) {
        update_session_diagnostic_limitations(session, uri, {});
        return Json::array({make_notif(std::move(params))});
    }

    std::vector<Json> collected;
    std::vector<Json> limitations;

    if (direct_facts_doc != nullptr && direct_facts_doc->is_object()) {
        collect_doc_diagnostics(session, uri, *direct_facts_doc, collected, limitations);
    }

    // Project any Cpp2 sourceMaps targeting this original URI by exact containing span.
    if (session.facts.contains("sourceMaps") && session.facts.at("sourceMaps").is_array()) {
        const string target_key = canonical_uri_key(uri);
        std::map<string, Json> by_gen_key;
        std::map<string, string> gen_uri_by_key;

        for (const auto& sm : session.facts.at("sourceMaps")) {
            if (!sm.is_object() || !sm.contains("generatedUri") || !sm.contains("originalUri") ||
                !sm.contains("generatedRange") || !sm.contains("originalRange")) {
                continue;
            }
            if (!sm.at("generatedUri").is_string() || !sm.at("originalUri").is_string()) {
                continue;
            }
            const string& orig_u = sm.at("originalUri").get_ref<const string&>();
            if (canonical_uri_key(orig_u) != target_key) {
                continue;
            }
            const string& gen_u = sm.at("generatedUri").get_ref<const string&>();
            const string gen_k = canonical_uri_key(gen_u);
            if (gen_k == target_key) {
                continue;
            }
            try {
                const LspRange gr = parse_range(sm.at("generatedRange"), "sourceMap.generatedRange");
                const LspRange orng = parse_range(sm.at("originalRange"), "sourceMap.originalRange");
                const auto& canonical_gen_uri = gen_uri_by_key.try_emplace(gen_k, gen_u).first->second;
                by_gen_key[gen_k]["segments"].push_back({
                    {"generated", {{"uri", canonical_gen_uri}, {"range", to_json(gr)}}},
                    {"original", {{"uri", uri}, {"range", to_json(orng)}}}
                });
            } catch (...) {
                limitations.push_back(make_limitation(
                    "invalid_sourcemap_entry",
                    "Skipped malformed sourceMap range entry during diagnostic mapping.",
                    uri, gen_u));
            }
        }

        for (const auto& [gen_k, source_map] : by_gen_key) {
            const string& gen_u = gen_uri_by_key[gen_k];
            string matched_gen_uri;
            const Json* gen_facts_doc = find_by_uri(fact_docs, gen_u, &matched_gen_uri);
            if (gen_facts_doc == nullptr || !gen_facts_doc->is_object()) {
                continue;
            }
            if (is_doc_stale(session, gen_u, gen_facts_doc)) {
                continue;
            }
            std::vector<Json> gen_diags;
            collect_doc_diagnostics(session, gen_u, *gen_facts_doc, gen_diags, limitations);

            auto project_range = [&](const Json& range) -> std::optional<Json> {
                const auto mapped = cpp2_editor_location(source_map, {{"uri", gen_u}, {"range", range}});
                if (!mapped.at("mapped").get<bool>()) return std::nullopt;
                return std::optional<Json>(std::in_place, mapped.at("location").at("range"));
            };
            for (Json& gd : gen_diags) {
                try {
                    const auto mapped = project_range(gd.at("range"));
                    if (!mapped.has_value()) {
                        limitations.push_back(make_limitation(
                            "unmappable_sourcemap_diagnostic",
                            "Generated diagnostic omitted: no unambiguous location in sourceMaps.",
                            uri, gen_u));
                        continue;
                    }
                    gd["range"] = *mapped;
                    if (gd.contains("relatedInformation") && gd.at("relatedInformation").is_array()) {
                        Json kept_rel = Json::array();
                        for (Json& rel : gd.at("relatedInformation")) {
                            if (!rel.is_object() || !rel.contains("location")) {
                                continue;
                            }
                            const Json& loc = rel.at("location");
                            if (loc.is_object() && loc.contains("uri") && loc.at("uri").is_string() &&
                                canonical_uri_key(loc.at("uri").get_ref<const string&>()) == gen_k) {
                                const auto mapped_rel = project_range(loc.at("range"));
                                if (!mapped_rel.has_value()) {
                                    limitations.push_back(make_limitation(
                                        "unmappable_sourcemap_related_information",
                                        "Related diagnostic location omitted: no exact containing span in sourceMaps.",
                                        uri, gen_u));
                                    continue;
                                }
                                rel["location"]["uri"] = uri;
                                rel["location"]["range"] = *mapped_rel;
                            }
                            kept_rel.push_back(std::move(rel));
                        }
                        if (!kept_rel.empty()) {
                            gd["relatedInformation"] = std::move(kept_rel);
                        } else {
                            gd.erase("relatedInformation");
                        }
                    }
                    collected.push_back(std::move(gd));
                } catch (...) {
                    limitations.push_back(make_limitation(
                        "unmappable_sourcemap_diagnostic",
                        "Generated diagnostic omitted due to invalid range during sourceMap projection.",
                        uri, gen_u));
                }
            }
        }
    }

    if (collected.size() > kMaxEmittedDiagnostics) {
        collected.resize(kMaxEmittedDiagnostics);
        limitations.push_back(make_limitation(
            "diagnostics_truncated",
            "Published diagnostics truncated to bounded maximum per notification.",
            uri));
    }

    Json out_diags = Json::array();
    for (auto& d : collected) {
        out_diags.push_back(std::move(d));
    }
    params["diagnostics"] = std::move(out_diags);

    update_session_diagnostic_limitations(session, uri, limitations);
    return Json::array({make_notif(std::move(params))});
}

} // namespace cx::editor
