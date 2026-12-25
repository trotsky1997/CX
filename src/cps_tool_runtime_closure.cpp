// SPDX-License-Identifier: Apache-2.0
#include "cps_tool_runtime_closure.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace cx::cps {
namespace {

using IdentityKey = std::tuple<string, string, string, string>;

IdentityKey key(const ToolIdentity& id) {
    return {id.package, id.component, id.configuration, id.target};
}

Json identity_json(const ToolIdentity& id) {
    return Json{{"package", id.package}, {"component", id.component},
                {"configuration", id.configuration}, {"target", id.target}};
}

Error invalid_manifest(const string& message) {
    return {"invalid-install-manifest", message, {}};
}

bool string_field(const Json& object, const char* name) {
    return !object.contains(name) || object.at(name).is_string();
}

string field(const Json& object, const char* name, const string& fallback = {}) {
    return object.contains(name) ? object.at(name).get<string>() : fallback;
}

// Manifest destinations are portable prefix-relative paths. Treat both slash
// styles as separators, including when reading a Windows manifest on Unix.
Result<string> relative_path(string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty() || path.front() == '/' || path.find(':') != string::npos ||
        std::any_of(path.begin(), path.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
        return std::unexpected(invalid_manifest("Invalid relative host runtime path."));
    const auto final = path.substr(path.find_last_of('/') == string::npos ? 0 : path.find_last_of('/') + 1);
    if (final.empty() || final == ".")
        return std::unexpected(invalid_manifest("Host runtime path names no file."));
    string result;
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto part = path.substr(start, end == string::npos ? string::npos : end - start);
        if (part == "..")
            return std::unexpected(invalid_manifest("Host runtime path contains parent traversal."));
        if (!part.empty() && part != ".") {
            if (!result.empty()) result += '/';
            result += part;
        }
        if (end == string::npos) break;
        start = end + 1;
    }
    if (result.empty())
        return std::unexpected(invalid_manifest("Host runtime path names no file."));
    return result;
}

struct RuntimeRecord {
    string path, configuration, target;
    Strings owners;
};

bool matches(const RuntimeRecord& record, const ToolIdentity& id) {
    return std::find(record.owners.begin(), record.owners.end(), id.component) != record.owners.end() &&
           (record.configuration.empty() || record.configuration == id.configuration) &&
           (record.target.empty() || record.target == id.target);
}

} // namespace

Result<Json> tool_runtime_closure(const Usage& usage, const Json& manifest,
                                  const std::vector<ResolvedToolIdentity>& identities) {
    if (!manifest.is_object() || !manifest.contains("package") ||
        !manifest.at("package").is_string() || field(manifest, "package").empty() ||
        !string_field(manifest, "configuration") || !manifest.contains("files") ||
        !manifest.at("files").is_array())
        return std::unexpected(invalid_manifest("Manifest requires a package and files array."));

    const auto package = field(manifest, "package");
    const auto configuration = field(manifest, "configuration");
    std::vector<RuntimeRecord> records;
    std::set<string> target_paths;
    for (const auto& entry : manifest.at("files")) {
        if (!entry.is_object() || !string_field(entry, "kind"))
            return std::unexpected(invalid_manifest("File entries must be objects with string kinds."));
        const auto kind = field(entry, "kind");
        if (kind == "runtime" || kind == "target-runtime") {
            if (!string_field(entry, "destination") || !string_field(entry, "path"))
                return std::unexpected(invalid_manifest("Invalid target runtime path field."));
            const auto spelling = field(entry, "destination", field(entry, "path"));
            if (!spelling.empty()) {
                auto path = relative_path(spelling);
                if (!path) return std::unexpected(path.error());
                target_paths.insert(*path);
            }
            continue;
        }
        if (kind != "host-runtime") continue;
        for (const auto* name : {"destination", "path", "component", "configuration", "target"})
            if (!string_field(entry, name))
                return std::unexpected(invalid_manifest("Invalid host runtime field."));
        auto path = relative_path(field(entry, "destination", field(entry, "path")));
        if (!path) return std::unexpected(path.error());
        RuntimeRecord record{*path, field(entry, "configuration", configuration),
                             field(entry, "target"), {}};
        const auto component = field(entry, "component");
        if (!component.empty()) record.owners.push_back(component);
        if (entry.contains("components")) {
            if (!entry.at("components").is_array())
                return std::unexpected(invalid_manifest("Host runtime components must be an array."));
            for (const auto& owner : entry.at("components")) {
                if (!owner.is_string() || owner.get<string>().empty())
                    return std::unexpected(invalid_manifest("Host runtime owners must be nonempty strings."));
                const auto name = owner.get<string>();
                if (std::find(record.owners.begin(), record.owners.end(), name) == record.owners.end())
                    record.owners.push_back(name);
            }
        }
        if (record.owners.empty())
            return std::unexpected(invalid_manifest("Host runtime entry has no owner."));
        records.push_back(std::move(record));
    }

    Json result{{"tools", Json::array()}, {"missing", Json::array()}, {"ambiguous", Json::array()}};
    std::map<string, std::vector<ToolIdentity>> bindings;
    for (const auto& binding : identities) {
        auto& list = bindings[binding.tool];
        if (std::none_of(list.begin(), list.end(), [&](const auto& id) { return key(id) == key(binding.identity); }))
            list.push_back(binding.identity);
    }

    std::set<string> seen_tools;
    std::vector<ToolIdentity> selected;
    for (const auto& tool : usage.tools) {
        if (!seen_tools.insert(tool).second) continue;
        const auto it = bindings.find(tool);
        if (it == bindings.end()) {
            result["missing"].push_back(Json{{"tool", tool}, {"reason", "identity-not-found"}});
            continue;
        }
        if (it->second.size() != 1) {
            Json candidates = Json::array();
            for (const auto& id : it->second) candidates.push_back(identity_json(id));
            result["ambiguous"].push_back(Json{{"tool", tool}, {"reason", "multiple-identities"},
                                               {"candidates", std::move(candidates)}});
            continue;
        }
        const auto& id = it->second.front();
        if (id.package.empty() || id.component.empty() || id.package != package) {
            result["missing"].push_back(Json{{"tool", tool}, {"reason", "identity-outside-manifest"},
                                             {"identity", identity_json(id)}});
            continue;
        }
        selected.push_back(id);
        result["tools"].push_back(Json{{"tool", tool}, {"identity", identity_json(id)},
                                       {"files", Json::array()}});
    }

    // Resolve ownership per component. A shared file can belong to several
    // components. An unspecified qualifier must not merge distinct selected
    // configurations or targets for the same component.
    std::vector<std::set<string>> files(selected.size());
    std::set<std::tuple<string, string, string, string>> reported;
    for (const auto& record : records) {
        for (const auto& owner : record.owners) {
            std::vector<std::size_t> candidates;
            std::set<IdentityKey> distinct;
            for (std::size_t i = 0; i < selected.size(); ++i) {
                if (selected[i].component == owner && matches(record, selected[i])) {
                    candidates.push_back(i);
                    distinct.insert(key(selected[i]));
                }
            }
            if (candidates.empty()) continue;
            if (distinct.size() > 1 || target_paths.contains(record.path)) {
                const string reason = distinct.size() > 1 ? "multiple-owners" : "target-runtime-collision";
                if (reported.insert({record.path, owner, record.configuration, record.target}).second) {
                    Json owners = Json::array();
                    std::set<IdentityKey> added;
                    for (auto i : candidates)
                        if (added.insert(key(selected[i])).second) owners.push_back(identity_json(selected[i]));
                    result["ambiguous"].push_back(Json{{"path", record.path}, {"component", owner},
                                                       {"reason", reason}, {"candidates", std::move(owners)}});
                }
                continue;
            }
            for (auto i : candidates) files[i].insert(record.path);
        }
    }
    for (std::size_t i = 0; i < files.size(); ++i)
        for (const auto& path : files[i]) result["tools"][i]["files"].push_back(path);
    return result;
}

} // namespace cx::cps
