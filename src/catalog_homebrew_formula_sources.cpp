// SPDX-License-Identifier: Apache-2.0
#include "catalog_homebrew_formula_sources.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

string trim(const string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

// Strip comments while preserving hashes inside quoted strings.
string uncomment(const string& s) {
    char quote = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (quote) {
            if (c == '\\' && i + 1 < s.size()) ++i;
            else if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') quote = c;
        else if (c == '#') return s.substr(0, i);
    }
    return s;
}

bool formula_path(const string& path, string& name) {
    if (path.compare(0, 8, "Formula/") != 0 || path.size() <= 11 ||
        path.compare(path.size() - 3, 3, ".rb") != 0 || path.find('\\') != string::npos) return false;
    std::size_t start = 8;
    while (start < path.size()) {
        const auto slash = path.find('/', start);
        const string part = path.substr(start, slash == string::npos ? string::npos : slash - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (slash == string::npos) {
            name = part.substr(0, part.size() - 3);
            if (name.empty()) return false;
            for (unsigned char c : name)
                if (!std::isalnum(c) && c != '+' && c != '-' && c != '_' && c != '.' && c != '@') return false;
            return true;
        }
        start = slash + 1;
    }
    return false;
}

void spaces(const string& s, std::size_t& pos) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
}

// Accept a single Ruby string literal. Interpolation and unfamiliar escapes
// are deliberately rejected so their values cannot be mistaken for literals.
bool quoted(const string& s, std::size_t& pos, string& value) {
    spaces(s, pos);
    if (pos == s.size() || (s[pos] != '\'' && s[pos] != '"')) return false;
    const char q = s[pos++];
    value.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == q) return true;
        if (q == '"' && c == '#' && pos < s.size() &&
            (s[pos] == '{' || s[pos] == '@' || s[pos] == '$')) return false;
        if (c == '\\') {
            if (pos == s.size()) return false;
            c = s[pos++];
            if (c == '\\' || c == q) value += c;
            else if (q == '"' && c == 'n') value += '\n';
            else if (q == '"' && c == 't') value += '\t';
            else if (q == '"' && c == 'r') value += '\r';
            else if (q == '"' && c == '#') value += '#';
            else return false;
        } else value += c;
    }
    return false;
}

bool done(const string& s, std::size_t pos) {
    spaces(s, pos);
    return pos == s.size();
}

bool symbol(const string& s, std::size_t& pos, string& value) {
    spaces(s, pos);
    if (pos == s.size() || s[pos++] != ':') return false;
    const auto begin = pos;
    while (pos < s.size() && (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '_')) ++pos;
    if (begin == pos) return false;
    value = s.substr(begin, pos - begin);
    return true;
}

bool dependency(const string& args, string& name, std::vector<string>& roles) {
    std::size_t pos = 0;
    if (!quoted(args, pos, name) || name.empty()) return false;
    spaces(args, pos);
    if (pos == args.size()) { roles.push_back("runtime"); return true; }
    if (args.compare(pos, 2, "=>") != 0) return false;
    pos += 2;
    spaces(args, pos);
    if (pos < args.size() && args[pos] == '[') {
        ++pos;
        for (;;) {
            string role;
            if (!symbol(args, pos, role)) return false;
            roles.push_back(role);
            spaces(args, pos);
            if (pos == args.size()) return false;
            if (args[pos] == ']') { ++pos; break; }
            if (args[pos++] != ',') return false;
        }
    } else {
        string role;
        if (!symbol(args, pos, role)) return false;
        roles.push_back(role);
    }
    if (!done(args, pos)) return false;
    for (const auto& role : roles)
        if (role != "build" && role != "test" && role != "optional" && role != "recommended" && role != "run") return false;
    return true;
}

// Only recognize conventional versioned archive names. Do not infer a
// version from arbitrary URLs, git refs, checksums or moving branch names.
string archive_version(const string& url) {
    static const std::regex archive(
        R"((?:/|^)(?:[A-Za-z0-9_][A-Za-z0-9_.+-]*-)?v?([0-9]+(?:\.[0-9]+){1,3}(?:[-_](?:alpha|beta|rc|pre)[0-9]*)?)\.(?:tar\.gz|tar\.bz2|tar\.xz|tgz|zip)$)");
    std::smatch match;
    if (url.compare(0, 8, "https://") != 0 && url.compare(0, 7, "http://") != 0) return {};
    if (!std::regex_search(url, match, archive)) return {};
    return match[1].str();
}

struct Frame {
    std::size_t indent;
    enum Kind { formula, platform, stable, skip } kind;
    string condition;
};

Json coordinates(const string& path, std::size_t line) {
    return Json{{"path", path}, {"line", line}};
}

void collect_source(CollectionBuilder& builder, const string& path, const string& name,
                    const string& source, const Bounds& bounds) {
    static const std::regex class_decl(R"(^class\s+([A-Z][A-Za-z0-9_]*)\s*<\s*Formula\s*$)");
    static const std::regex platform_decl(R"(^(on_macos|on_linux|on_arm|on_intel)\s+do\s*$)");
    static const std::regex block_decl(R"((?:\bdo(?:\s*\|[^|]*\|)?\s*$)|^(?:def|if|unless|case|begin|while|until|for|class|module)\b)");
    std::vector<Frame> frames;
    Json metadata = Json::object();
    Json deps = Json::array();
    string class_name, version, url;
    Json revision = 0;
    bool partial = false, found = false, ambiguous = false;
    std::size_t class_line = 0;
    auto issue = [&](std::size_t line, const string& code, const string& message) {
        partial = true;
        builder.issue(path, code, "Line " + std::to_string(line) + ": " + message);
    };
    if (source.size() > bounds.max_shard_bytes) {
        builder.issue(path, "homebrew_source_size", "Formula source exceeds the configured shard size limit");
        return;
    }
    std::istringstream input(source);
    string raw;
    std::size_t line = 0;
    while (std::getline(input, raw)) {
        ++line;
        const auto offset = raw.find_first_not_of(" \t\r");
        if (offset == string::npos) continue;
        const string text = trim(uncomment(raw.substr(offset)));
        if (text.empty()) continue;
        const std::size_t indent = offset;
        if (!frames.empty() && text == "end" && indent == frames.back().indent) {
            frames.pop_back();
            continue;
        }
        if (!frames.empty() && frames.back().kind == Frame::skip) continue;
        std::smatch match;
        if (frames.empty()) {
            if (std::regex_match(text, match, class_decl)) {
                if (found) {
                    ambiguous = true;
                    issue(line, "homebrew_multiple_formulas", "Multiple Formula classes in one source file");
                    break;
                }
                found = true;
                class_name = match[1].str();
                class_line = line;
                frames.push_back({indent, Frame::formula, {}});
            }
            continue;
        }
        if (indent <= frames.back().indent) {
            issue(line, "homebrew_source_structure", "Unexpected indentation or block terminator");
            break;
        }
        if (frames.size() >= bounds.max_depth) {
            issue(line, "homebrew_source_depth", "Source nesting exceeds the configured limit");
            break;
        }
        if (std::regex_match(text, match, platform_decl)) {
            frames.push_back({indent, Frame::platform, match[1].str()});
            continue;
        }
        if (text == "stable do") {
            frames.push_back({indent, Frame::stable, {}});
            continue;
        }
        if (text == "head do" || text.compare(0, 9, "resource ") == 0 || text == "bottle do" ||
            text == "test do" || text == "livecheck do" || text.compare(0, 4, "def ") == 0) {
            if (std::regex_search(text, block_decl)) frames.push_back({indent, Frame::skip, {}});
            continue;
        }
        const auto sep = text.find_first_of(" \t(");
        const string key = text.substr(0, sep);
        string args = sep == string::npos ? string{} : trim(text.substr(sep));
        if (!args.empty() && args.front() == '(' && args.back() == ')')
            args = trim(args.substr(1, args.size() - 2));
        Json conditions = Json::array();
        for (const auto& frame : frames)
            if (frame.kind == Frame::platform) conditions.push_back(frame.condition);
        if (key == "depends_on") {
            string dep_name;
            std::vector<string> roles;
            if (!dependency(args, dep_name, roles)) {
                issue(line, "homebrew_dynamic_dependency", "Unsupported depends_on declaration");
                continue;
            }
            for (const auto& role : roles) {
                Json dep{{"name", dep_name}, {"requirement", ""},
                         {"role", role == "run" ? string("runtime") : role},
                         {"source", coordinates(path, line)}};
                if (!conditions.empty()) dep["conditions"] = conditions;
                deps.push_back(dep);
            }
        } else if (key == "desc" || key == "homepage" || key == "license" || key == "url" || key == "version") {
            std::size_t pos = 0;
            string value;
            if (!quoted(args, pos, value) || !done(args, pos)) {
                issue(line, "homebrew_dynamic_metadata", "Unsupported " + key + " declaration");
                continue;
            }
            if (!conditions.empty()) {
                if (!metadata.contains("conditionalMetadata")) metadata["conditionalMetadata"] = Json::array();
                metadata["conditionalMetadata"].push_back(Json{{"field", key}, {"value", value},
                    {"conditions", conditions}, {"source", coordinates(path, line)}});
                issue(line, "homebrew_conditional_metadata", "Conditional " + key + " has no single unconditional value");
            } else if (key == "version") {
                if (!version.empty() && version != value) {
                    issue(line, "homebrew_conflicting_version", "Conflicting literal versions");
                    ambiguous = true;
                }
                version = value;
            } else if (key == "url") {
                if (!url.empty() && url != value) {
                    issue(line, "homebrew_conflicting_url", "Conflicting stable URLs");
                    ambiguous = true;
                }
                url = value;
            } else metadata[key] = value;
        } else if (key == "revision") {
            if (!conditions.empty() || args.empty() ||
                !std::all_of(args.begin(), args.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
                issue(line, "homebrew_dynamic_metadata", "Unsupported revision declaration");
                continue;
            }
            try {
                revision = std::stoull(args);
            } catch (const std::exception&) {
                issue(line, "homebrew_dynamic_metadata", "Revision is out of range");
            }
        } else if (key == "sha256" || key == "desc" || key == "deprecate!" || key == "disable!" ||
                   key == "conflicts_with" || key == "keg_only" || key == "option" || key == "uses_from_macos" ||
                   key == "fails_with" || key == "patch" || key == "link_overwrite") {
            // These declarations are outside the supported metadata subset.
            // uses_from_macos can carry a dependency, so report its omission.
            if (key == "uses_from_macos") issue(line, "homebrew_unsupported_dependency", "uses_from_macos is not resolved");
            if (std::regex_search(text, block_decl)) frames.push_back({indent, Frame::skip, {}});
        } else {
            issue(line, "homebrew_unsupported_source", "Unsupported declaration or conditional form");
            if (std::regex_search(text, block_decl)) frames.push_back({indent, Frame::skip, {}});
        }
    }
    if (!frames.empty()) issue(line, "homebrew_source_structure", "Unclosed source block");
    if (!found) {
        builder.issue(path, "homebrew_missing_formula_class", "No ordinary Formula subclass found");
        return;
    }
    if (ambiguous) return;
    string basis = "literal";
    if (version.empty()) {
        version = archive_version(url);
        basis = "url";
    }
    if (version.empty()) {
        builder.issue(path, "homebrew_unresolved_version", "No static stable version or conventional versioned archive URL");
        return;
    }
    metadata["provider"] = "homebrew";
    metadata["sourcePath"] = path;
    metadata["source"] = coordinates(path, class_line);
    metadata["className"] = class_name;
    metadata["currentSnapshotOnly"] = true;
    metadata["versionBasis"] = basis;
    metadata["partial"] = partial;
    if (!url.empty()) metadata["url"] = url;
    builder.add(name, version, "formula:" + name, revision,
                Json{{"kind", "formula"}}, deps, metadata, path);
}

} // namespace

CollectionResult collect_homebrew_formula_sources(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "homebrew", bounds);
    std::size_t files=0;
    for (const auto& entry : input.documents) {
        string name;
        if (formula_path(entry.first, name)) {
            ++files;
            collect_source(builder, entry.first, name, entry.second, bounds);
        }
    }
    if(!files) builder.issue("", "homebrew_missing_sources", "Supply the checkout root containing Formula/*.rb");
    return builder.finish("supplied Formula/ Ruby source snapshot; static stable metadata and dependencies", false);
}

} // namespace cx::upstream_native
