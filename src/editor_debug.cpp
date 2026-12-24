// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t kMaxJsonDepth = 16;
constexpr std::size_t kMaxJsonNodes = 4096;
constexpr std::size_t kMaxStringBytes = 32768;
constexpr std::size_t kMaxArraySize = 512;
constexpr std::size_t kMaxObjectKeys = 512;
constexpr std::size_t kMaxArgs = 512;
constexpr std::size_t kMaxAdapterArgs = 128;
constexpr std::size_t kMaxEnvEntries = 512;
constexpr std::size_t kMaxSourceMapEntries = 512;
constexpr std::size_t kMaxDirEntries = 256;
constexpr std::size_t kMaxCpp2Maps = 512;
constexpr std::size_t kMaxLineMappings = 2048;

bool is_blank(std::string_view sv) {
    return std::all_of(sv.begin(), sv.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
}

char ascii_lower(char ch) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

char ascii_upper(char ch) {
    return static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

bool starts_with_icase(std::string_view sv, std::string_view prefix) {
    return sv.size() >= prefix.size() && iequals(sv.substr(0, prefix.size()), prefix);
}

void validate_json_bounds(const Json& value, std::size_t depth, std::size_t& nodes) {
    ++nodes;
    if (nodes > kMaxJsonNodes) {
        cx::fail("cx.editor.debug.input_too_large", "Debug configuration input exceeds maximum JSON node limit");
    }
    if (depth > kMaxJsonDepth) {
        cx::fail("cx.editor.debug.input_too_large", "Debug configuration input exceeds maximum nesting depth");
    }

    if (value.is_string()) {
        const auto& s = value.get_ref<const string&>();
        if (s.size() > kMaxStringBytes) {
            cx::fail("cx.editor.debug.input_too_large", "Debug configuration string exceeds maximum length");
        }
        if (s.find('\0') != string::npos) {
            cx::fail("cx.editor.debug.invalid_params", "Debug configuration strings must not contain NUL bytes");
        }
        return;
    }

    if (value.is_array()) {
        if (value.size() > kMaxArraySize) {
            cx::fail("cx.editor.debug.input_too_large", "Debug configuration array exceeds maximum element limit");
        }
        for (const auto& elem : value) {
            validate_json_bounds(elem, depth + 1, nodes);
        }
        return;
    }

    if (value.is_object()) {
        if (value.size() > kMaxObjectKeys) {
            cx::fail("cx.editor.debug.input_too_large", "Debug configuration object exceeds maximum key limit");
        }
        for (const auto& [key, val] : value.items()) {
            if (key.size() > kMaxStringBytes) {
                cx::fail("cx.editor.debug.input_too_large", "Debug configuration key exceeds maximum length");
            }
            if (key.find('\0') != string::npos) {
                cx::fail("cx.editor.debug.invalid_params", "Debug configuration keys must not contain NUL bytes");
            }
            validate_json_bounds(val, depth + 1, nodes);
        }
    }
}

std::optional<int> hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return std::nullopt;
}

string percent_decode(std::string_view sv) {
    string out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] != '%') {
            out.push_back(sv[i]);
            continue;
        }
        if (i + 2 >= sv.size()) {
            cx::fail("cx.editor.debug.invalid_uri", "Incomplete percent-encoding in file URI");
        }
        auto hi = hex_digit(sv[i + 1]);
        auto lo = hex_digit(sv[i + 2]);
        if (!hi || !lo) {
            cx::fail("cx.editor.debug.invalid_uri", "Invalid hex digit in file URI percent-encoding");
        }
        const int byte = (*hi << 4) | *lo;
        if (byte == 0) {
            cx::fail("cx.editor.debug.invalid_uri", "Decoded NUL byte in file URI");
        }
        out.push_back(static_cast<char>(byte));
        i += 2;
    }
    return out;
}

bool is_unreserved_uri_char(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
           ch == '-' || ch == '.' || ch == '_' || ch == '~';
}

string percent_encode_path(std::string_view sv, bool preserve_drive_colon) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    string out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(sv[i]);
        if (is_unreserved_uri_char(ch) || ch == '/') {
            out.push_back(static_cast<char>(ch));
        } else if (preserve_drive_colon && i == 1 && ch == ':' &&
                   std::isalpha(static_cast<unsigned char>(sv[0])) != 0) {
            out.push_back(':');
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4) & 0x0F]);
            out.push_back(kHex[ch & 0x0F]);
        }
    }
    return out;
}

bool is_windows_drive_prefix(std::string_view sv) {
    return sv.size() >= 2 && std::isalpha(static_cast<unsigned char>(sv[0])) != 0 && sv[1] == ':' &&
           (sv.size() == 2 || sv[2] == '/' || sv[2] == '\\');
}

bool is_unc_path(std::string_view sv) {
    return sv.size() >= 5 && sv[0] == '\\' && sv[1] == '\\' && sv[2] != '\\';
}

bool has_uri_scheme(std::string_view sv) {
    const std::size_t pos = sv.find("://");
    if (pos == std::string_view::npos || pos < 2) {
        return false;
    }
    if (std::isalpha(static_cast<unsigned char>(sv[0])) == 0) {
        return false;
    }
    for (std::size_t i = 1; i < pos; ++i) {
        const unsigned char ch = static_cast<unsigned char>(sv[i]);
        if (std::isalnum(ch) == 0 && ch != '+' && ch != '-' && ch != '.') {
            return false;
        }
    }
    return true;
}

bool is_file_uri(std::string_view sv) {
    return starts_with_icase(sv, "file://");
}

string lexical_normalize_path(std::string_view raw, bool prefer_windows_sep) {
    if (raw.empty()) {
        return {};
    }

    const bool win_drive = is_windows_drive_prefix(raw);
    const bool win_unc = is_unc_path(raw);
    const bool posix_abs = !win_drive && !win_unc && raw.front() == '/';
    const bool has_backslash = raw.find('\\') != std::string_view::npos;
    const bool windows_style = win_drive || win_unc || (!posix_abs && (prefer_windows_sep || has_backslash));
    const char sep = windows_style ? '\\' : '/';

    string root;
    std::size_t idx = 0;
    bool rooted = false;

    if (win_drive) {
        rooted = true;
        root.push_back(ascii_upper(raw[0]));
        root.push_back(':');
        root.push_back('\\');
        idx = 2;
        while (idx < raw.size() && (raw[idx] == '/' || raw[idx] == '\\')) {
            ++idx;
        }
    } else if (win_unc) {
        rooted = true;
        idx = 2;
        const std::size_t host_start = idx;
        while (idx < raw.size() && raw[idx] != '/' && raw[idx] != '\\') {
            ++idx;
        }
        const std::string_view host = raw.substr(host_start, idx - host_start);
        while (idx < raw.size() && (raw[idx] == '/' || raw[idx] == '\\')) {
            ++idx;
        }
        const std::size_t share_start = idx;
        while (idx < raw.size() && raw[idx] != '/' && raw[idx] != '\\') {
            ++idx;
        }
        const std::string_view share = raw.substr(share_start, idx - share_start);
        if (host.empty() || share.empty()) {
            cx::fail("cx.editor.debug.invalid_params", "Malformed UNC path missing server or share");
        }
        root = "\\\\";
        root.append(host);
        root.push_back('\\');
        root.append(share);
        while (idx < raw.size() && (raw[idx] == '/' || raw[idx] == '\\')) {
            ++idx;
        }
    } else if (posix_abs) {
        rooted = true;
        root = "/";
        while (idx < raw.size() && raw[idx] == '/') {
            ++idx;
        }
    }

    std::vector<std::string_view> parts;
    while (idx < raw.size()) {
        while (idx < raw.size() && (raw[idx] == '/' || raw[idx] == '\\')) {
            ++idx;
        }
        if (idx >= raw.size()) {
            break;
        }
        const std::size_t seg_start = idx;
        while (idx < raw.size() && raw[idx] != '/' && raw[idx] != '\\') {
            ++idx;
        }
        const std::string_view seg = raw.substr(seg_start, idx - seg_start);
        if (seg == ".") {
            continue;
        }
        if (seg == "..") {
            if (!parts.empty() && parts.back() != "..") {
                parts.pop_back();
            } else if (!rooted) {
                parts.push_back(seg);
            }
            continue;
        }
        parts.push_back(seg);
    }

    string out = root;
    if (win_unc && !parts.empty()) {
        out.push_back('\\');
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out.push_back(sep);
        }
        out.append(parts[i]);
    }
    if (out.empty()) {
        return ".";
    }
    return out;
}

string file_uri_to_path(std::string_view uri, bool prefer_windows_sep) {
    if (!is_file_uri(uri)) {
        cx::fail("cx.editor.debug.invalid_uri", "Expected file:// URI");
    }
    std::string_view rest = uri.substr(7);
    if (rest.empty()) {
        cx::fail("cx.editor.debug.invalid_uri", "Empty file:// URI");
    }

    std::string_view authority;
    std::string_view path_part;
    if (rest.front() == '/') {
        path_part = rest;
    } else {
        const std::size_t slash = rest.find('/');
        if (slash == std::string_view::npos) {
            authority = rest;
            path_part = "";
        } else {
            authority = rest.substr(0, slash);
            path_part = rest.substr(slash);
        }
    }

    const string decoded_auth = percent_decode(authority);
    if (!decoded_auth.empty() && !iequals(decoded_auth, "localhost")) {
        if (is_windows_drive_prefix(decoded_auth)) {
            cx::fail("cx.editor.debug.invalid_uri", "Windows file URI must use three slashes (file:///C:/...)");
        }
        const string decoded_path = percent_decode(path_part);
        string unc = "\\\\" + decoded_auth;
        for (char ch : decoded_path) {
            unc.push_back(ch == '/' ? '\\' : ch);
        }
        return lexical_normalize_path(unc, true);
    }

    if (path_part.empty()) {
        cx::fail("cx.editor.debug.invalid_uri", "file:// URI is missing a path");
    }
    string decoded_path = percent_decode(path_part);
    if (decoded_path.size() >= 3 && decoded_path.front() == '/' &&
        is_windows_drive_prefix(decoded_path.substr(1))) {
        decoded_path.erase(decoded_path.begin());
        return lexical_normalize_path(decoded_path, true);
    }
    return lexical_normalize_path(decoded_path, prefer_windows_sep);
}

bool is_absolute_path_string(std::string_view p) {
    return is_windows_drive_prefix(p) || is_unc_path(p) || (!p.empty() && p.front() == '/');
}

string normalize_path_or_uri(std::string_view raw, std::string_view base_dir, bool prefer_windows_sep) {
    if (is_file_uri(raw)) {
        return file_uri_to_path(raw, prefer_windows_sep);
    }
    if (has_uri_scheme(raw)) {
        cx::fail("cx.editor.debug.invalid_uri", "Only file:// URIs are supported in debug path fields");
    }
    if (is_absolute_path_string(raw) || base_dir.empty()) {
        return lexical_normalize_path(raw, prefer_windows_sep);
    }
    string joined(base_dir);
    if (joined.back() != '/' && joined.back() != '\\') {
        joined.push_back('/');
    }
    joined.append(raw);
    return lexical_normalize_path(joined, prefer_windows_sep);
}

std::optional<string> path_to_file_uri(std::string_view p) {
    if (p.empty()) {
        return std::nullopt;
    }
    if (is_windows_drive_prefix(p)) {
        string slash_path;
        slash_path.reserve(p.size() + 1);
        slash_path.push_back(ascii_upper(p[0]));
        slash_path.push_back(':');
        if (p.size() == 2) {
            slash_path.push_back('/');
        } else {
            for (std::size_t i = 2; i < p.size(); ++i) {
                slash_path.push_back(p[i] == '\\' ? '/' : p[i]);
            }
        }
        return "file:///" + percent_encode_path(slash_path, true);
    }
    if (is_unc_path(p)) {
        std::string_view rest = p.substr(2);
        const std::size_t slash = rest.find_first_of("\\/");
        if (slash == std::string_view::npos || slash == 0) {
            return std::nullopt;
        }
        const std::string_view host = rest.substr(0, slash);
        string tail;
        tail.reserve(rest.size() - slash);
        for (char ch : rest.substr(slash)) {
            tail.push_back(ch == '\\' ? '/' : ch);
        }
        return "file://" + percent_encode_path(host, false) + percent_encode_path(tail, false);
    }
    if (p.front() == '/') {
        return "file://" + percent_encode_path(p, false);
    }
    return std::nullopt;
}

bool looks_like_windows_path(std::string_view raw) {
    if (is_windows_drive_prefix(raw) || is_unc_path(raw)) {
        return true;
    }
    if (is_file_uri(raw)) {
        const string decoded = file_uri_to_path(raw, false);
        return is_windows_drive_prefix(decoded) || is_unc_path(decoded);
    }
    return raw.find('\\') != std::string_view::npos;
}

bool has_path_separators_or_uri(std::string_view raw) {
    return is_file_uri(raw) || has_uri_scheme(raw) || is_windows_drive_prefix(raw) ||
           raw.find('/') != std::string_view::npos || raw.find('\\') != std::string_view::npos;
}

string require_non_blank_string(const Json& val, std::string_view field_name) {
    if (!val.is_string()) {
        cx::fail("cx.editor.debug.invalid_params", string("Field '") + string(field_name) + "' must be a string");
    }
    const string& s = val.get_ref<const string&>();
    if (is_blank(s)) {
        cx::fail("cx.editor.debug.invalid_params", string("Field '") + string(field_name) + "' must not be empty");
    }
    return s;
}

std::vector<string> require_string_array(const Json& val, std::string_view field_name, std::size_t max_items,
                                         bool disallow_blank_items) {
    if (!val.is_array()) {
        cx::fail("cx.editor.debug.invalid_params", string("Field '") + string(field_name) + "' must be an array");
    }
    if (val.size() > max_items) {
        cx::fail("cx.editor.debug.input_too_large",
                 string("Field '") + string(field_name) + "' exceeds maximum array length");
    }
    std::vector<string> out;
    out.reserve(val.size());
    for (const auto& elem : val) {
        if (!elem.is_string()) {
            cx::fail("cx.editor.debug.invalid_params",
                     string("Elements of '") + string(field_name) + "' must be strings");
        }
        const string& s = elem.get_ref<const string&>();
        if (disallow_blank_items && is_blank(s)) {
            cx::fail("cx.editor.debug.invalid_params",
                     string("Elements of '") + string(field_name) + "' must not be empty");
        }
        out.push_back(s);
    }
    return out;
}

std::int64_t require_positive_integer(const Json& val, std::string_view field_name) {
    if (!val.is_number_integer()) {
        cx::fail("cx.editor.debug.invalid_params",
                 string("Field '") + string(field_name) + "' must be a positive integer");
    }
    if (val.is_number_unsigned()) {
        const auto u = val.get<std::uint64_t>();
        if (u == 0 || u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            cx::fail("cx.editor.debug.invalid_params",
                     string("Field '") + string(field_name) + "' is out of valid PID range");
        }
        return static_cast<std::int64_t>(u);
    }
    const auto s = val.get<std::int64_t>();
    if (s <= 0) {
        cx::fail("cx.editor.debug.invalid_params",
                 string("Field '") + string(field_name) + "' must be greater than zero");
    }
    return s;
}

std::int64_t require_non_negative_integer(const Json& val, std::string_view field_name) {
    if (!val.is_number_integer()) {
        cx::fail("cx.editor.debug.invalid_params",
                 string("Field '") + string(field_name) + "' must be a non-negative integer");
    }
    if (val.is_number_unsigned()) {
        const auto u = val.get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            cx::fail("cx.editor.debug.invalid_params",
                     string("Field '") + string(field_name) + "' overflows 64-bit integer");
        }
        return static_cast<std::int64_t>(u);
    }
    const auto s = val.get<std::int64_t>();
    if (s < 0) {
        cx::fail("cx.editor.debug.invalid_params",
                 string("Field '") + string(field_name) + "' must be non-negative");
    }
    return s;
}

Json validate_cpp2_map_entry(const Json& entry) {
    if (!entry.is_object()) {
        cx::fail("cx.editor.debug.invalid_params", "Each cpp2Maps entry must be an object");
    }
    static const std::set<string> kAllowedEntryKeys = {
        "source", "sourcePath", "sourceUri", "cpp2",
        "generated", "generatedPath", "generatedUri", "cpp",
        "unit", "module", "mappings"
    };
    for (const auto& [k, _] : entry.items()) {
        if (!kAllowedEntryKeys.contains(k)) {
            cx::fail("cx.editor.debug.unknown_key", "Unknown cpp2Maps entry key: " + k);
        }
    }

    auto pick_first = [&](std::initializer_list<const char*> keys) -> std::optional<string> {
        std::optional<string> found;
        for (const char* k : keys) {
            if (entry.contains(k)) {
                if (found.has_value()) {
                    cx::fail("cx.editor.debug.conflicting_keys",
                             string("Conflicting alias keys in cpp2Maps entry around '") + k + "'");
                }
                found = require_non_blank_string(entry.at(k), k);
            }
        }
        return found;
    };

    auto source = pick_first({"source", "sourcePath", "sourceUri", "cpp2"});
    auto generated = pick_first({"generated", "generatedPath", "generatedUri", "cpp"});
    if (!source || !generated) {
        cx::fail("cx.editor.debug.invalid_params",
                 "Each cpp2Maps entry must include both a source (.cpp2) and generated (.cpp) path or URI");
    }

    Json out = Json::object();
    out["source"] = *source;
    out["generated"] = *generated;
    if (entry.contains("unit")) {
        out["unit"] = require_non_blank_string(entry.at("unit"), "unit");
    }
    if (entry.contains("module")) {
        out["module"] = require_non_blank_string(entry.at("module"), "module");
    }

    if (entry.contains("mappings")) {
        const Json& maps = entry.at("mappings");
        if (!maps.is_array()) {
            cx::fail("cx.editor.debug.invalid_params", "cpp2Maps.mappings must be an array");
        }
        if (maps.size() > kMaxLineMappings) {
            cx::fail("cx.editor.debug.input_too_large", "cpp2Maps.mappings exceeds maximum entry limit");
        }
        Json norm_mappings = Json::array();
        for (const auto& item : maps) {
            if (item.is_array()) {
                if (item.size() != 2) {
                    cx::fail("cx.editor.debug.invalid_params",
                             "Array-form cpp2Maps.mappings item must have [sourceLine, generatedLine]");
                }
                Json m = Json::object();
                m["sourceLine"] = require_non_negative_integer(item.at(0), "mappings[0]");
                m["generatedLine"] = require_non_negative_integer(item.at(1), "mappings[1]");
                norm_mappings.push_back(std::move(m));
            } else if (item.is_object()) {
                static const std::set<string> kMappingKeys = {
                    "sourceLine", "generatedLine", "sourceColumn", "generatedColumn"
                };
                for (const auto& [mk, _] : item.items()) {
                    if (!kMappingKeys.contains(mk)) {
                        cx::fail("cx.editor.debug.unknown_key", "Unknown cpp2Maps mapping key: " + mk);
                    }
                }
                if (!item.contains("sourceLine") || !item.contains("generatedLine")) {
                    cx::fail("cx.editor.debug.invalid_params",
                             "Object-form cpp2Maps.mappings item requires sourceLine and generatedLine");
                }
                Json m = Json::object();
                m["sourceLine"] = require_non_negative_integer(item.at("sourceLine"), "sourceLine");
                m["generatedLine"] = require_non_negative_integer(item.at("generatedLine"), "generatedLine");
                if (item.contains("sourceColumn")) {
                    m["sourceColumn"] = require_non_negative_integer(item.at("sourceColumn"), "sourceColumn");
                }
                if (item.contains("generatedColumn")) {
                    m["generatedColumn"] =
                        require_non_negative_integer(item.at("generatedColumn"), "generatedColumn");
                }
                norm_mappings.push_back(std::move(m));
            } else {
                cx::fail("cx.editor.debug.invalid_params",
                         "cpp2Maps.mappings items must be objects or 2-element integer arrays");
            }
        }
        out["mappings"] = std::move(norm_mappings);
    }
    return out;
}

struct DebugConfigSpec {
    std::optional<string> name;
    std::optional<string> profile_name;
    std::optional<string> backend;
    std::optional<string> request;
    std::optional<string> program;
    std::optional<std::vector<string>> argv;
    std::optional<string> cwd;
    std::map<string, string> env;
    std::map<string, string> source_map;
    std::optional<string> pdb;
    std::optional<std::vector<string>> pdb_dirs;
    std::optional<std::vector<string>> module_dirs;
    std::optional<bool> stop_on_entry;
    std::optional<std::int64_t> process_id;
    std::optional<string> adapter_program;
    std::optional<std::vector<string>> adapter_args;
    std::vector<Json> cpp2_maps;
};

void apply_config_layer(DebugConfigSpec& spec, const Json& layer, bool allow_workspace_meta,
                        bool allow_profile_selector) {
    if (!layer.is_object()) {
        cx::fail("cx.editor.debug.invalid_params", "Debug configuration layer must be a JSON object");
    }

    static const std::set<string> kBaseKeys = {
        "name", "backend", "request", "program", "args", "argv", "cwd", "env", "sourceMap",
        "pdb", "pdbDirs", "symbolSearchPath", "moduleDirs", "additionalSOLibSearchPath",
        "stopOnEntry", "processId", "adapter", "adapterProgram", "adapterArgs",
        "cpp2Maps", "sourceMaps"
    };

    for (const auto& [k, _] : layer.items()) {
        if (kBaseKeys.contains(k)) {
            continue;
        }
        if (allow_workspace_meta && (k == "defaultProfile" || k == "profiles")) {
            continue;
        }
        if (allow_profile_selector && k == "profile") {
            continue;
        }
        cx::fail("cx.editor.debug.unknown_key", "Unknown debug configuration key: " + k);
    }

    if (layer.contains("args") && layer.contains("argv")) {
        cx::fail("cx.editor.debug.conflicting_keys", "Cannot specify both 'args' and 'argv' in the same layer");
    }
    if (layer.contains("pdbDirs") && layer.contains("symbolSearchPath")) {
        cx::fail("cx.editor.debug.conflicting_keys",
                 "Cannot specify both 'pdbDirs' and 'symbolSearchPath' in the same layer");
    }
    if (layer.contains("moduleDirs") && layer.contains("additionalSOLibSearchPath")) {
        cx::fail("cx.editor.debug.conflicting_keys",
                 "Cannot specify both 'moduleDirs' and 'additionalSOLibSearchPath' in the same layer");
    }
    if (layer.contains("adapter") && (layer.contains("adapterProgram") || layer.contains("adapterArgs"))) {
        cx::fail("cx.editor.debug.conflicting_keys",
                 "Cannot mix 'adapter' object with 'adapterProgram' or 'adapterArgs' in the same layer");
    }
    if (layer.contains("cpp2Maps") && layer.contains("sourceMaps")) {
        cx::fail("cx.editor.debug.conflicting_keys",
                 "Cannot specify both 'cpp2Maps' and 'sourceMaps' in the same layer");
    }

    if (layer.contains("name")) {
        spec.name = require_non_blank_string(layer.at("name"), "name");
    }
    if (layer.contains("backend")) {
        const string b = require_non_blank_string(layer.at("backend"), "backend");
        if (b != "cxdap" && b != "gdb" && b != "lldb" && b != "msvc") {
            cx::fail("cx.editor.debug.unknown_backend", "Unsupported debug backend: " + b);
        }
        spec.backend = b;
    }
    if (layer.contains("request")) {
        const string r = require_non_blank_string(layer.at("request"), "request");
        if (r != "launch" && r != "attach") {
            cx::fail("cx.editor.debug.invalid_request", "Unsupported DAP request type: " + r);
        }
        spec.request = r;
    }
    if (layer.contains("program")) {
        spec.program = require_non_blank_string(layer.at("program"), "program");
    }
    if (layer.contains("args")) {
        spec.argv = require_string_array(layer.at("args"), "args", kMaxArgs, false);
    }
    if (layer.contains("argv")) {
        spec.argv = require_string_array(layer.at("argv"), "argv", kMaxArgs, false);
    }
    if (layer.contains("cwd")) {
        spec.cwd = require_non_blank_string(layer.at("cwd"), "cwd");
    }
    if (layer.contains("env")) {
        const Json& env = layer.at("env");
        if (!env.is_object()) {
            cx::fail("cx.editor.debug.invalid_params", "Field 'env' must be an object mapping strings to strings");
        }
        for (const auto& [k, v] : env.items()) {
            if (k.empty() || k.find('=') != string::npos) {
                cx::fail("cx.editor.debug.invalid_params", "Environment variable name must be non-empty without '='");
            }
            if (!v.is_string()) {
                cx::fail("cx.editor.debug.invalid_params",
                         "Environment variable value for '" + k + "' must be a string");
            }
            spec.env[k] = v.get<string>();
            if (spec.env.size() > kMaxEnvEntries) {
                cx::fail("cx.editor.debug.input_too_large", "Environment variable count exceeds maximum limit");
            }
        }
    }
    if (layer.contains("sourceMap")) {
        const Json& sm = layer.at("sourceMap");
        if (!sm.is_object()) {
            cx::fail("cx.editor.debug.invalid_params",
                     "Field 'sourceMap' must be an object mapping source prefixes to target prefixes");
        }
        for (const auto& [k, v] : sm.items()) {
            if (is_blank(k)) {
                cx::fail("cx.editor.debug.invalid_params", "sourceMap keys must not be empty");
            }
            spec.source_map[k] = require_non_blank_string(v, "sourceMap[" + k + "]");
            if (spec.source_map.size() > kMaxSourceMapEntries) {
                cx::fail("cx.editor.debug.input_too_large", "sourceMap entry count exceeds maximum limit");
            }
        }
    }
    if (layer.contains("pdb")) {
        spec.pdb = require_non_blank_string(layer.at("pdb"), "pdb");
    }
    if (layer.contains("pdbDirs")) {
        spec.pdb_dirs = require_string_array(layer.at("pdbDirs"), "pdbDirs", kMaxDirEntries, true);
    }
    if (layer.contains("symbolSearchPath")) {
        spec.pdb_dirs = require_string_array(layer.at("symbolSearchPath"), "symbolSearchPath", kMaxDirEntries, true);
    }
    if (layer.contains("moduleDirs")) {
        spec.module_dirs = require_string_array(layer.at("moduleDirs"), "moduleDirs", kMaxDirEntries, true);
    }
    if (layer.contains("additionalSOLibSearchPath")) {
        spec.module_dirs = require_string_array(layer.at("additionalSOLibSearchPath"), "additionalSOLibSearchPath",
                                                kMaxDirEntries, true);
    }
    if (layer.contains("stopOnEntry")) {
        if (!layer.at("stopOnEntry").is_boolean()) {
            cx::fail("cx.editor.debug.invalid_params", "Field 'stopOnEntry' must be a boolean");
        }
        spec.stop_on_entry = layer.at("stopOnEntry").get<bool>();
    }
    if (layer.contains("processId")) {
        spec.process_id = require_positive_integer(layer.at("processId"), "processId");
    }
    if (layer.contains("adapterProgram")) {
        spec.adapter_program = require_non_blank_string(layer.at("adapterProgram"), "adapterProgram");
    }
    if (layer.contains("adapterArgs")) {
        spec.adapter_args = require_string_array(layer.at("adapterArgs"), "adapterArgs", kMaxAdapterArgs, false);
    }
    if (layer.contains("adapter")) {
        const Json& ad = layer.at("adapter");
        if (!ad.is_object()) {
            cx::fail("cx.editor.debug.invalid_params", "Field 'adapter' must be an object");
        }
        for (const auto& [ak, _] : ad.items()) {
            if (ak != "program" && ak != "args") {
                cx::fail("cx.editor.debug.unknown_key", "Unknown adapter configuration key: " + ak);
            }
        }
        if (ad.contains("program")) {
            spec.adapter_program = require_non_blank_string(ad.at("program"), "adapter.program");
        }
        if (ad.contains("args")) {
            spec.adapter_args = require_string_array(ad.at("args"), "adapter.args", kMaxAdapterArgs, false);
        }
    }
    const Json* maps_ptr = nullptr;
    if (layer.contains("cpp2Maps")) {
        maps_ptr = &layer.at("cpp2Maps");
    } else if (layer.contains("sourceMaps")) {
        maps_ptr = &layer.at("sourceMaps");
    }
    if (maps_ptr != nullptr) {
        if (!maps_ptr->is_array()) {
            cx::fail("cx.editor.debug.invalid_params", "cpp2Maps/sourceMaps must be an array");
        }
        if (maps_ptr->size() > kMaxCpp2Maps) {
            cx::fail("cx.editor.debug.input_too_large", "cpp2Maps exceeds maximum entry limit");
        }
        spec.cpp2_maps.clear();
        spec.cpp2_maps.reserve(maps_ptr->size());
        for (const auto& item : *maps_ptr) {
            spec.cpp2_maps.push_back(validate_cpp2_map_entry(item));
        }
    }
}

string join_semicolon(const std::vector<string>& items) {
    string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out.push_back(';');
        }
        out.append(items[i]);
    }
    return out;
}

void append_fact_source_maps(const Json& facts, std::vector<Json>& target) {
    if (!facts.is_object() || !facts.contains("sourceMaps")) {
        return;
    }
    const Json& sm = facts.at("sourceMaps");
    if (!sm.is_array()) {
        return;
    }
    for (const auto& item : sm) {
        if (target.size() >= kMaxCpp2Maps) {
            break;
        }
        if (!item.is_object()) {
            continue;
        }
        auto pick_str = [&](std::initializer_list<const char*> keys) -> std::optional<string> {
            for (const char* k : keys) {
                if (item.contains(k) && item.at(k).is_string() && !is_blank(item.at(k).get_ref<const string&>())) {
                    return item.at(k).get<string>();
                }
            }
            return std::nullopt;
        };
        auto src = pick_str({"source", "sourcePath", "sourceUri", "cpp2"});
        auto gen = pick_str({"generated", "generatedPath", "generatedUri", "cpp"});
        if (!src || !gen) {
            continue;
        }
        Json entry = Json::object();
        entry["source"] = *src;
        entry["generated"] = *gen;
        if (item.contains("unit") && item.at("unit").is_string()) {
            entry["unit"] = item.at("unit");
        }
        if (item.contains("module") && item.at("module").is_string()) {
            entry["module"] = item.at("module");
        }
        if (item.contains("mappings") && item.at("mappings").is_array()) {
            entry["mappings"] = item.at("mappings");
        }
        target.push_back(std::move(entry));
    }
}

} // namespace

Json debug_configuration(Session& session, const Json& params) {
    if (!params.is_null() && !params.is_object()) {
        cx::fail("cx.editor.debug.invalid_params", "debug_configuration params must be a JSON object or null");
    }

    std::size_t node_count = 0;
    validate_json_bounds(params, 0, node_count);

    const Json effective_params = params.is_null() ? Json::object() : params;
    std::optional<string> requested_profile;
    if (effective_params.contains("profile")) {
        requested_profile = require_non_blank_string(effective_params.at("profile"), "profile");
    }

    DebugConfigSpec spec;
    const Json* debug_cfg = nullptr;
    if (session.configuration.is_object() && session.configuration.contains("debug") &&
        !session.configuration.at("debug").is_null()) {
        debug_cfg = &session.configuration.at("debug");
        if (!debug_cfg->is_object()) {
            cx::fail("cx.editor.debug.invalid_params", "Session.configuration.debug must be an object");
        }
        std::size_t cfg_nodes = 0;
        validate_json_bounds(*debug_cfg, 0, cfg_nodes);
        apply_config_layer(spec, *debug_cfg, true, false);

        if (!requested_profile && debug_cfg->contains("defaultProfile")) {
            requested_profile = require_non_blank_string(debug_cfg->at("defaultProfile"), "defaultProfile");
        }
        if (requested_profile) {
            if (!debug_cfg->contains("profiles") || !debug_cfg->at("profiles").is_object()) {
                cx::fail("cx.editor.debug.unknown_profile",
                         "Requested debug profile '" + *requested_profile + "' but no debug profiles are configured");
            }
            const Json& profiles = debug_cfg->at("profiles");
            if (!profiles.contains(*requested_profile)) {
                cx::fail("cx.editor.debug.unknown_profile", "Unknown debug profile: " + *requested_profile);
            }
            apply_config_layer(spec, profiles.at(*requested_profile), false, false);
        }
    } else if (requested_profile) {
        cx::fail("cx.editor.debug.unknown_profile",
                 "Requested debug profile '" + *requested_profile + "' but Session.configuration.debug is absent");
    }
    spec.profile_name = requested_profile;

    apply_config_layer(spec, effective_params, false, true);

    if (!spec.backend) spec.backend = "cxdap";
    const string& backend = *spec.backend;
    const string request = spec.request.value_or("launch");
    if (backend == "cxdap" && request != "launch")
        cx::fail("cx.editor.debug.unsupported_request", "CXDAP controls only a program explicitly launched by its own CXDBG session");

    if (request == "launch") {
        if (!spec.program) {
            cx::fail("cx.editor.debug.missing_program", "Launch configuration requires a non-empty 'program' path");
        }
        if (spec.process_id) {
            cx::fail("cx.editor.debug.conflicting_keys", "'processId' cannot be set for a launch configuration");
        }
    } else {
        if (!spec.process_id) {
            cx::fail("cx.editor.debug.missing_process_id",
                     "Attach configuration requires a positive integer 'processId'");
        }
        if (spec.argv) {
            cx::fail("cx.editor.debug.conflicting_keys", "'args'/'argv' cannot be set for an attach configuration");
        }
    }

    const string raw_root = session.root.empty() ? string{} : cx::u8(session.root);
    bool prefer_windows = (backend == "msvc") || (!raw_root.empty() && looks_like_windows_path(raw_root));
    if (!prefer_windows && spec.cwd && looks_like_windows_path(*spec.cwd)) {
        prefer_windows = true;
    }
    if (!prefer_windows && spec.program && looks_like_windows_path(*spec.program)) {
        prefer_windows = true;
    }
    if (!prefer_windows && spec.pdb && looks_like_windows_path(*spec.pdb)) {
        prefer_windows = true;
    }

    const string normalized_root = raw_root.empty() ? string{} : normalize_path_or_uri(raw_root, {}, prefer_windows);
    const string normalized_cwd =
        spec.cwd ? normalize_path_or_uri(*spec.cwd, normalized_root, prefer_windows) : normalized_root;
    if (backend == "cxdap" && (is_unc_path(normalized_root) || is_unc_path(normalized_cwd)))
        cx::fail("cx.editor.debug.invalid_params", "CXDAP requires a local workspace and working directory");
    const string path_base = !normalized_cwd.empty() ? normalized_cwd : normalized_root;

    std::optional<string> normalized_program;
    if (spec.program) {
        normalized_program = normalize_path_or_uri(*spec.program, path_base, prefer_windows);
        if (backend == "cxdap" && is_unc_path(*normalized_program))
            cx::fail("cx.editor.debug.invalid_params", "CXDAP requires a local program path");
    }
    std::optional<string> normalized_pdb;
    if (spec.pdb) {
        normalized_pdb = normalize_path_or_uri(*spec.pdb, path_base, prefer_windows);
    }

    std::vector<string> normalized_pdb_dirs;
    if (spec.pdb_dirs) {
        normalized_pdb_dirs.reserve(spec.pdb_dirs->size());
        for (const auto& d : *spec.pdb_dirs) {
            normalized_pdb_dirs.push_back(normalize_path_or_uri(d, path_base, prefer_windows));
        }
    }

    std::vector<string> normalized_module_dirs;
    if (spec.module_dirs) {
        normalized_module_dirs.reserve(spec.module_dirs->size());
        for (const auto& d : *spec.module_dirs) {
            normalized_module_dirs.push_back(normalize_path_or_uri(d, path_base, prefer_windows));
        }
    }

    Json normalized_source_map = Json::object();
    for (const auto& [k, v] : spec.source_map) {
        const string nk = is_file_uri(k) ? file_uri_to_path(k, prefer_windows) : k;
        const string nv = is_file_uri(v) ? file_uri_to_path(v, prefer_windows)
                                         : (is_absolute_path_string(v) || path_base.empty()
                                                ? lexical_normalize_path(v, prefer_windows)
                                                : normalize_path_or_uri(v, path_base, prefer_windows));
        normalized_source_map[nk] = nv;
    }

    append_fact_source_maps(session.facts, spec.cpp2_maps);
    Json normalized_cpp2_maps = Json::array();
    for (const auto& entry : spec.cpp2_maps) {
        const string src = normalize_path_or_uri(entry.at("source").get_ref<const string&>(), path_base, prefer_windows);
        const string gen =
            normalize_path_or_uri(entry.at("generated").get_ref<const string&>(), path_base, prefer_windows);
        Json item = Json::object();
        item["source"] = src;
        item["generated"] = gen;
        if (auto uri = path_to_file_uri(src)) {
            item["sourceUri"] = *uri;
        } else {
            item["sourceUri"] = nullptr;
        }
        if (auto uri = path_to_file_uri(gen)) {
            item["generatedUri"] = *uri;
        } else {
            item["generatedUri"] = nullptr;
        }
        if (entry.contains("unit")) {
            item["unit"] = entry.at("unit");
        }
        if (entry.contains("module")) {
            item["module"] = entry.at("module");
        }
        if (entry.contains("mappings")) {
            item["mappings"] = entry.at("mappings");
        }
        normalized_cpp2_maps.push_back(std::move(item));
    }

    Json adapter = Json::object();
    adapter["transport"] = "stdio";
    adapter["wireFormat"] = "dap-content-length";
    if (spec.adapter_program) {
        const string& raw_prog = *spec.adapter_program;
        adapter["program"] =
            has_path_separators_or_uri(raw_prog) ? normalize_path_or_uri(raw_prog, path_base, prefer_windows) : raw_prog;
        adapter["explicitlyConfigured"] = true;
        adapter["source"] = "explicit";
        if (spec.adapter_args) {
            adapter["args"] = *spec.adapter_args;
        } else if (backend == "gdb") {
            adapter["args"] = Json::array({"--interpreter=dap"});
        } else if (backend == "cxdap") {
            adapter["args"] = Json::array({"--stdio"});
            if (!normalized_root.empty()) { adapter["args"].push_back("--root"); adapter["args"].push_back(normalized_root); }
        } else {
            adapter["args"] = Json::array();
        }
    } else if (backend == "cxdap") {
        if (spec.adapter_args) cx::fail("cx.editor.debug.invalid_params", "Custom adapterArgs require an explicit adapter program");
        adapter["program"] = "cx";
        adapter["args"] = Json::array({"dap", "--backend", "cxdap"});
        if (!normalized_root.empty()) {
            adapter["args"].push_back("--root"); adapter["args"].push_back(normalized_root);
        }
        adapter["explicitlyConfigured"] = false;
        adapter["source"] = "cx-owned-default";
        adapter["engine"] = "cxdbg";
    } else if (backend == "gdb") {
        adapter["program"] = "gdb";
        adapter["args"] = spec.adapter_args ? Json(*spec.adapter_args) : Json::array({"--interpreter=dap"});
        adapter["explicitlyConfigured"] = false;
        adapter["source"] = "backend-default";
    } else if (backend == "lldb") {
        adapter["program"] = "lldb-dap";
        adapter["args"] = spec.adapter_args ? Json(*spec.adapter_args) : Json::array();
        adapter["explicitlyConfigured"] = false;
        adapter["source"] = "backend-default";
    } else {
        adapter["program"] = nullptr;
        adapter["args"] = spec.adapter_args ? Json(*spec.adapter_args) : Json::array();
        adapter["explicitlyConfigured"] = false;
        adapter["source"] = "unconfigured-external";
    }

    const string adapter_id = (backend == "msvc") ? "cppvsdbg" : backend;
    Json init_args = Json::object();
    init_args["clientID"] = "cx";
    init_args["clientName"] = "cx";
    init_args["adapterID"] = adapter_id;
    init_args["pathFormat"] = "path";
    init_args["linesStartAt1"] = true;
    init_args["columnsStartAt1"] = true;
    init_args["supportsVariableType"] = true;
    init_args["supportsRunInTerminalRequest"] = false;
    init_args["supportsArgsCanBeInterpretedByShell"] = false;

    const string config_name = spec.name.value_or("cx: " + backend + " " + request);
    const bool stop_on_entry = spec.stop_on_entry.value_or(false);

    Json req_args = Json::object();
    req_args["name"] = config_name;
    req_args["request"] = request;
    if (normalized_program) {
        req_args["program"] = *normalized_program;
    }
    if (request == "launch") {
        req_args["args"] = spec.argv ? Json(*spec.argv) : Json::array();
        if (!normalized_cwd.empty()) {
            req_args["cwd"] = normalized_cwd;
        }
        req_args["stopOnEntry"] = stop_on_entry;
        if (backend == "gdb") {
            req_args["stopAtBeginningOfMainSubprogram"] = stop_on_entry;
        }
    } else {
        req_args["processId"] = *spec.process_id;
        if (!normalized_cwd.empty()) {
            req_args["cwd"] = normalized_cwd;
        }
        if (spec.stop_on_entry.has_value()) {
            req_args["stopOnEntry"] = *spec.stop_on_entry;
        }
    }

    Json env_json = Json::object();
    for (const auto& [k, v] : spec.env) {
        env_json[k] = v;
    }
    if (!env_json.empty()) {
        req_args["env"] = env_json;
    }
    if (!normalized_source_map.empty()) {
        req_args["sourceMap"] = normalized_source_map;
    }
    if (backend != "cxdap" && normalized_pdb) {
        req_args["pdb"] = *normalized_pdb;
    }
    if (backend == "cxdap" && normalized_pdb) {
        if (is_unc_path(*normalized_pdb) || normalized_pdb->starts_with("//"))
            cx::fail("cx.editor.debug.invalid_params", "CXDAP symbolFile requires an explicit local file");
        req_args["symbolFile"] = *normalized_pdb;
    }
    if (backend != "cxdap" && !normalized_pdb_dirs.empty()) {
        req_args["pdbDirs"] = normalized_pdb_dirs;
        if (backend == "msvc") {
            Json symbol_opts = Json::object();
            symbol_opts["searchPaths"] = normalized_pdb_dirs;
            req_args["symbolOptions"] = std::move(symbol_opts);
            req_args["symbolSearchPath"] = join_semicolon(normalized_pdb_dirs);
        }
    }
    if (backend != "cxdap" && !normalized_module_dirs.empty()) {
        req_args["moduleDirs"] = normalized_module_dirs;
        if (backend == "gdb" || backend == "lldb") {
            req_args["additionalSOLibSearchPath"] = join_semicolon(normalized_module_dirs);
        }
    }

    Json artifacts = Json::object();
    artifacts["root"] = normalized_root.empty() ? Json(nullptr) : Json(normalized_root);
    if (auto root_uri = path_to_file_uri(normalized_root)) {
        artifacts["rootUri"] = *root_uri;
    } else {
        artifacts["rootUri"] = nullptr;
    }
    artifacts["cwd"] = normalized_cwd.empty() ? Json(nullptr) : Json(normalized_cwd);
    if (auto cwd_uri = path_to_file_uri(normalized_cwd)) {
        artifacts["cwdUri"] = *cwd_uri;
    } else {
        artifacts["cwdUri"] = nullptr;
    }
    artifacts["executable"] = normalized_program ? Json(*normalized_program) : Json(nullptr);
    if (normalized_program) {
        if (auto prog_uri = path_to_file_uri(*normalized_program)) {
            artifacts["executableUri"] = *prog_uri;
        } else {
            artifacts["executableUri"] = nullptr;
        }
    } else {
        artifacts["executableUri"] = nullptr;
    }
    artifacts["pdb"] = normalized_pdb ? Json(*normalized_pdb) : Json(nullptr);
    if (normalized_pdb) {
        if (auto pdb_uri = path_to_file_uri(*normalized_pdb)) {
            artifacts["pdbUri"] = *pdb_uri;
        } else {
            artifacts["pdbUri"] = nullptr;
        }
    } else {
        artifacts["pdbUri"] = nullptr;
    }
    artifacts["pdbDirs"] = normalized_pdb_dirs;
    artifacts["moduleDirs"] = normalized_module_dirs;

    Json capabilities = Json::object();
    capabilities["delegatedToAdapter"] = backend != "cxdap";
    capabilities["knownBeforeInitialize"] = false;
    capabilities["adapterCapabilities"] = nullptr;
    capabilities["note"] = backend == "cxdap"
        ? "Capabilities come from the CXDAP initialize response; this configuration does not launch CXDBG."
        : "Adapter capabilities are determined exclusively from the external adapter DAP initialize response.";
    if (backend == "cxdap") {
        capabilities["engine"] = "cxdbg";
        capabilities["offlineDebugMaterials"] = {{"explicitSymbolFile", true}, {"loadedSources", true},
            {"sourceContent", false}, {"sourceBreakpoints", false}, {"embeddedPathsOpened", false},
            {"explicitPrefixMapping",true},{"symbolRecordQueries",true},{"dwarfDieQueries",true}};
    }

    Json source_mapping = Json::object();
    source_mapping["sourceMap"] = normalized_source_map;
    source_mapping["cpp2Maps"] = normalized_cpp2_maps;
    source_mapping["hasCpp2Metadata"] = !normalized_cpp2_maps.empty();
    if (backend == "cxdap") {
        source_mapping["consumedByEngine"] = false;
        source_mapping["prefixMapsConsumedByAdapter"]=true;
        source_mapping["cpp2MapsConsumedByAdapter"]=false;
    }

    Json runtime_policy = Json::object();
    runtime_policy["launchesProcess"] = false;
    runtime_policy["synthesizesEvents"] = false;
    runtime_policy["performsPathLookup"] = false;
    runtime_policy["readsFiles"] = false;

    Json result = Json::object();
    result["format"] = "cx-debug-configuration/1";
    result["backend"] = backend;
    result["request"] = request;
    result["name"] = config_name;
    result["profile"] = spec.profile_name ? Json(*spec.profile_name) : Json(nullptr);
    result["transport"] = "stdio";
    result["adapter"] = std::move(adapter);
    result["capabilities"] = std::move(capabilities);
    result["initializeArguments"] = std::move(init_args);
    result["requestArguments"] = std::move(req_args);
    result["artifacts"] = std::move(artifacts);
    result["sourceMapping"] = std::move(source_mapping);
    result["runtimePolicy"] = std::move(runtime_policy);
    return result;
}

} // namespace cx::editor
