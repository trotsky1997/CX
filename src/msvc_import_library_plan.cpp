// SPDX-License-Identifier: Apache-2.0
#include "msvc_import_library_plan.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>

namespace cx::msvc {
namespace {

using std::string;

[[noreturn]] void invalid(const string& message) {
    fail("msvc_import_library_plan", message);
}

string text(const Json& value, const string& label) {
    if (!value.is_string() || value.get<string>().empty()) invalid(label + " must be a non-empty string");
    return value.get<string>();
}

string folded(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool suffix_ci(const Path& value, const string& suffix) {
    const auto name = u8(value.filename());
    if (name.size() < suffix.size()) return false;
    return folded(name.substr(name.size() - suffix.size())) == folded(suffix);
}

Path resolve(const Path& root, const Json& value, const string& label) {
    Path candidate = path(text(value, label));
    if (!candidate.is_absolute()) candidate = root / candidate;
    return candidate.lexically_normal();
}

string normalized_key(const Path& value) {
    return folded(u8(value.lexically_normal()));
}

Json path_array(const Json& value, const Path& root, const string& label) {
    if (!value.is_array()) invalid(label + " must be an array");
    Json result = Json::array();
    std::set<string> seen;
    for (const auto& item : value) {
        const Path p = resolve(root, item, label + " entry");
        const auto rendered = u8(p);
        if (seen.insert(normalized_key(p)).second) result.push_back(rendered);
    }
    return result;
}

} // namespace

Json import_library_plan(const Json& project, const Path& project_directory) {
    if (!project.is_object()) invalid("project must be an object");
    const Path root = fs::absolute(project_directory).lexically_normal();
    const Json configurations = project.value("configurations", Json::array());
    if (!configurations.is_array()) invalid("configurations must be an array");

    Json entries = Json::array();
    std::set<string> configuration_names;
    for (const auto& configuration : configurations) {
        if (!configuration.is_object()) invalid("configuration entries must be objects");
        const string name = text(configuration.value("name", Json()), "configuration.name");
        if (!configuration_names.insert(name).second) invalid("duplicate configuration: " + name);
        const Json targets = configuration.value("targets", Json::array());
        if (!targets.is_array()) invalid("configuration.targets must be an array");
        for (const auto& target : targets) {
            if (!target.is_object()) invalid("target entries must be objects");
            const string kind = target.value("kind", string{});
            if (kind != "shared") continue;
            if (!target.contains("output")) invalid("shared target requires output");
            const Path dll = resolve(root, target.at("output"), "target.output");
            if (!suffix_ci(dll, ".dll")) invalid("shared target output must be a .dll");

            Json entry{{"configuration", name}, {"dll", u8(dll)},
                       {"runtimeDllConsumers", Json::array()}};
            if (target.contains("importLibrary")) {
                const Path import_library = resolve(root, target.at("importLibrary"), "target.importLibrary");
                if (!suffix_ci(import_library, ".lib")) invalid("target.importLibrary must be a .lib");
                entry["importLibrary"] = u8(import_library);
                entry["importLibraryExplicit"] = true;
            } else {
                entry["importLibrary"] = nullptr;
                entry["importLibraryExplicit"] = false;
            }
            for (const auto* field : {"definitionFile", "exp", "pdb"}) {
                if (!target.contains(field)) continue;
                const Path artifact = resolve(root, target.at(field), string("target.") + field);
                const string expected = string(".") + (string(field) == "definitionFile" ? "def" : field);
                if (!suffix_ci(artifact, expected)) invalid(string("target.") + field + " has an invalid extension");
                entry[field] = u8(artifact);
            }
            if (target.contains("runtimeDllConsumers"))
                entry["runtimeDllConsumers"] = path_array(target.at("runtimeDllConsumers"), root,
                                                           "target.runtimeDllConsumers");
            entries.push_back(std::move(entry));
        }
    }
    return Json{{"format", "cx-msvc-import-library-plan/1"},
                {"projectDirectory", u8(root)}, {"configurations", std::move(entries)}};
}

} // namespace cx::msvc
