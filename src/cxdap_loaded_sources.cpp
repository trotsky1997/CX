// SPDX-License-Identifier: Apache-2.0
#include "cxdap_loaded_sources.hpp"
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::debug {
namespace {

// Lexical normalization only. Reject parent components, drive-relative paths
// and NULs so a supplied path cannot escape a selected root through traversal.
struct NormalPath {
    string text;
    bool absolute = false;
    bool network = false;
};

std::optional<NormalPath> normalize(const string& input) {
    if (input.find('\0') != string::npos) return std::nullopt;
    string s = input;
    std::replace(s.begin(), s.end(), '\\', '/');
    NormalPath out;
    std::size_t pos = 0;
    const auto letter = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    };
    if (s.size() >= 2 && letter(s[0]) && s[1] == ':') {
        if (s.size() < 3 || s[2] != '/') return std::nullopt;
        out.text = s.substr(0, 3);
        out.absolute = true;
        pos = 3;
    } else if (s.starts_with("//")) {
        out.text = "//";
        out.absolute = true;
        out.network = true;
        pos = 2;
    } else if (s.starts_with('/')) {
        out.text = "/";
        out.absolute = true;
        pos = 1;
    }
    while (pos < s.size()) {
        const auto end = s.find('/', pos);
        const auto part = s.substr(pos, end == string::npos ? string::npos : end - pos);
        if (part == "..") return std::nullopt;
        if (!part.empty() && part != ".") {
            if (!out.text.empty() && out.text.back() != '/') out.text += '/';
            out.text += part;
        }
        if (end == string::npos) break;
        pos = end + 1;
    }
    return out;
}

bool under(const string& path, const string& prefix) {
    if (prefix.empty()) return false;
    return path == prefix || (path.size() > prefix.size() &&
        path.compare(0, prefix.size(), prefix) == 0 &&
        (prefix.back() == '/' || path[prefix.size()] == '/'));
}

string join(const string& base, const string& suffix) {
    if (suffix.empty()) return base;
    if (base.empty()) return suffix;
    return base + (base.back() == '/' ? "" : "/") + suffix;
}

string basename_of(const string& path) {
    const auto pos = path.find_last_of("/\\");
    return pos == string::npos ? path : path.substr(pos + 1);
}

string local_path(const string& input, const string& root) {
    const auto p = normalize(input);
    if (!p || p->network) throw std::invalid_argument("invalid local source path");
    const auto full = p->absolute ? p->text : join(root, p->text);
    if (!under(full, root)) throw std::invalid_argument("source path outside selected root");
    return full;
}

struct Entry {
    std::optional<DapSourceFile> file;
    std::vector<string> recorded;
};

struct Mapping {
    string from, to;
};

} // namespace

DapLoadedSources::DapLoadedSources(const DebugMaterials& materials,
    const string& selected_root, const std::vector<DapSourceFile>& files,
    const std::vector<DapSourceMap>& maps) {
    const auto root_path = normalize(selected_root);
    if (!root_path || !root_path->absolute || root_path->network)
        throw std::invalid_argument("selected source root must be an absolute local path");
    const string root = root_path->text;
    std::map<string, Entry> local;
    for (const auto& file : files) {
        const auto path = local_path(file.path, root);
        if (path == root || file.path.empty())
            throw std::invalid_argument("source file must name a file within the selected root");
        if (local.contains(path)) throw std::invalid_argument("duplicate source file");
        local[path].file = file;
    }
    std::vector<Mapping> mappings;
    for (const auto& map : maps) {
        const auto from = normalize(map.recorded_prefix);
        if (!from || from->text.empty()) throw std::invalid_argument("invalid source map prefix");
        const auto to = local_path(map.local_prefix, root);
        for (const auto& existing : mappings)
            if (existing.from == from->text) throw std::invalid_argument("duplicate source map prefix");
        mappings.push_back({from->text, to});
    }
    std::sort(mappings.begin(), mappings.end(), [](const Mapping& a, const Mapping& b) {
        return a.from.size() > b.from.size();
    });
    std::vector<editor::DapSourcePathMapping> rules;
    for(const auto& map:mappings) rules.push_back({map.from,map.to});
    if(std::none_of(rules.begin(),rules.end(),[](const auto& rule) { return rule.source_prefix=="."; }))
        rules.push_back({".",root});
    if(std::none_of(rules.begin(),rules.end(),[&](const auto& rule) { return rule.source_prefix==root; }))
        rules.push_back({root,root});
    DebugMaterials identities;
    std::set<string> known;
    for(const auto& line:materials.lines)
        if(const auto path=normalize(line.source);path && !path->text.empty() && known.insert(path->text).second) {
            MaterialLine identity; identity.source=path->text; identities.lines.push_back(std::move(identity));
        }
    mapping_.emplace(identities,rules);
    if(mapping_->configuration_error()!=editor::SourceMappingError::none)
        throw std::invalid_argument("source mapping cannot represent the explicit prefix configuration");

    // Keep original recorded strings as lookup keys, even when normalization
    // cannot safely produce a local candidate.
    std::map<string, Entry> recorded_only;
    std::map<string, string> resolved;
    for (const auto& line : materials.lines) {
        if (line.source.empty() || resolved.contains(line.source) || recorded_only.contains(line.source)) continue;
        const auto p = normalize(line.source);
        std::optional<string> candidate;
        if (p && !p->text.empty()) {
            const auto mapped=mapping_->from_source(p->text);
            if(mapped && under(mapped.source->local_path,root)) candidate=mapped.source->local_path;
        }
        const bool explicit_mapping=p && std::any_of(mappings.begin(),mappings.end(),
            [&](const Mapping& map) { return under(p->text,map.from); });
        if (candidate && (local.contains(*candidate) || explicit_mapping)) {
            local[*candidate].recorded.push_back(line.source);
            resolved.emplace(line.source, *candidate);
        } else recorded_only.emplace(line.source, Entry{});
    }

    std::int64_t next_reference = 1;
    for (const auto& [path, entry] : local) {
        Json source{{"name", basename_of(path)}, {"path", path}};
        if (entry.file && entry.file->content) {
            const auto& file=*entry.file;
            if (next_reference == std::numeric_limits<std::int64_t>::max())
                throw std::overflow_error("source references exhausted");
            const auto ref = next_reference++;
            source["sourceReference"] = ref;
            Json body{{"content", *file.content}};
            if (!file.mime_type.empty()) body["mimeType"] = file.mime_type;
            bodies_.emplace(ref, std::move(body));
        }
        if(!entry.file) source["origin"]="Explicit source prefix mapping; source content was not opened";
        if (!entry.recorded.empty()) {
            auto paths = entry.recorded;
            std::sort(paths.begin(), paths.end());
            source["adapterData"] = {{"recordedPaths", paths}};
        }
        local_records_.emplace(path,entry.recorded);
        if(source.contains("sourceReference"))
            reference_sources_.emplace(source["sourceReference"].get<std::int64_t>(),source);
        sources_.push_back(source);
        for (const auto& original : entry.recorded) recorded_.emplace(original, source);
    }
    for (const auto& [path, unused] : recorded_only) {
        (void)unused;
        auto name = basename_of(path);
        if (name.empty()) name = path;
        Json source{{"name", name}, {"adapterData", {{"recordedPath", path}}}};
        sources_.push_back(source);
        recorded_.emplace(path, std::move(source));
    }
}

Json DapLoadedSources::loaded_sources_body() const {
    return Json{{"sources", sources_}};
}

std::optional<Json> DapLoadedSources::source_body(std::int64_t reference) const {
    if (reference <= 0) return std::nullopt;
    const auto it = bodies_.find(reference);
    if (it == bodies_.end()) return std::nullopt;
    return std::optional<Json>{std::in_place, it->second};
}

std::optional<Json> DapLoadedSources::source_for_path(const string& recorded_path) const {
    const auto it = recorded_.find(recorded_path);
    if (it == recorded_.end()) return std::nullopt;
    return std::optional<Json>{std::in_place, it->second};
}
DapSourceIdentity DapLoadedSources::resolve_request(const Json& source) const {
    const auto failure=[](string error) { return DapSourceIdentity{{},std::move(error)}; };
    if(!source.is_object()) return failure("source must be an object");
    string path;
    if(source.contains("path")) {
        if(!source["path"].is_string()) return failure("source.path must be a string");
        path=source["path"].get<string>();
    }
    std::int64_t reference=0;
    if(source.contains("sourceReference")) {
        const auto& value=source["sourceReference"];
        if(value.is_number_unsigned()) {
            const auto number=value.get<std::uint64_t>();
            if(number>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                return failure("sourceReference is outside the session reference range");
            reference=static_cast<std::int64_t>(number);
        } else if(value.is_number_integer()) reference=value.get<std::int64_t>();
        else return failure("sourceReference must be an integer");
        if(reference<0) return failure("sourceReference must not be negative");
    }
    if(reference) {
        const auto found=reference_sources_.find(reference);
        if(found==reference_sources_.end()) return failure("sourceReference is not registered in this session");
        const auto registered=found->second["path"].get<string>();
        if(!path.empty()) {
            const auto normalized=normalize(path);
            if(!normalized || normalized->text!=registered)
                return failure("source.path and sourceReference identify different sources");
        }
        const auto rows=local_records_.find(registered);
        return {rows==local_records_.end()?std::vector<string>{}:rows->second,{}};
    }
    if(path.empty()) return failure("source requires a path or a registered positive reference");
    if(recorded_.contains(path)) return {{path},{}};
    const auto normalized=normalize(path);
    if(!normalized) return failure("source path cannot be normalized without parent traversal");
    if(const auto local=local_records_.find(normalized->text);local!=local_records_.end()) return {local->second,{}};
    if(mapping_) {
        const auto mapped=mapping_->from_source(normalized->text);
        if(mapped) {
            std::vector<string> aliases;
            for(const auto& [original,descriptor]:recorded_) {
                (void)descriptor; const auto alias=normalize(original);
                if(alias && alias->text==mapped.source->source_path) aliases.push_back(original);
            }
            if(!aliases.empty()) return {std::move(aliases),{}};
        }
    }
    return failure("source is not present in the explicitly supplied material/source snapshot");
}

} // namespace cx::debug
