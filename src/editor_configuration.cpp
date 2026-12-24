// SPDX-License-Identifier: Apache-2.0
#include "backend_extensions.hpp"
#include "manifest.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <vector>

namespace cx::editor {
namespace {

const Json* member(const Json& value, std::string_view key) {
    if (!value.is_object()) return nullptr;
    const auto it = value.find(std::string(key));
    return it == value.end() ? nullptr : &*it;
}

Json object_or_empty(const Json* value) {
    return value && value->is_object() ? *value : Json::object();
}

bool secret_name(std::string_view name) {
    std::string lower;
    lower.reserve(name.size());
    for (unsigned char c : name) lower.push_back(static_cast<char>(std::tolower(c)));
    return lower.find("secret") != std::string::npos ||
           lower.find("token") != std::string::npos ||
           lower.find("password") != std::string::npos ||
           lower.find("credential") != std::string::npos ||
           lower.find("private_key") != std::string::npos ||
           lower.find("private-key") != std::string::npos;
}

Json without_secret_values(const Json& value) {
    if (value.is_object()) {
        Json result = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (secret_name(it.key())) {
                result[it.key()] = "<redacted>";
            } else {
                result[it.key()] = without_secret_values(it.value());
            }
        }
        return result;
    }
    if (value.is_array()) {
        Json result = Json::array();
        for (const auto& item : value) result.push_back(without_secret_values(item));
        return result;
    }
    return value;
}

Json select_fields(const Json& source, std::initializer_list<std::string_view> keys) {
    Json result = Json::object();
    for (const auto key : keys) {
        if (const auto* value = member(source, key)) result[std::string(key)] = without_secret_values(*value);
    }
    return result;
}

Json target_entry(const Json& target, const std::string& name) {
    Json entry = select_fields(target, {"name", "kind", "type", "toolchain", "compiler", "sources",
                                        "source", "include", "includes", "defines", "dependencies",
                                        "features", "options", "output", "language"});
    if (!entry.contains("name")) entry["name"] = name;
    return entry;
}

Json named_targets(const Json& raw) {
    Json result = Json::array();
    const auto* targets = member(raw, "targets");
    if (!targets) return result;
    if (targets->is_array()) {
        for (const auto& target : *targets) {
            std::string name;
            if (const auto* n = member(target, "name"); n && n->is_string()) name = n->get<std::string>();
            result.push_back(target_entry(target, name));
        }
    } else if (targets->is_object()) {
        for (auto it = targets->begin(); it != targets->end(); ++it)
            result.push_back(target_entry(it.value(), it.key()));
    }
    return result;
}

Json source_mapping(const Json& raw) {
    Json mapping = Json::object();
    mapping["mode"] = "regex";
    mapping["defaultSourceGlobs"] = Json::array({"src/**/*.c", "src/**/*.cc", "src/**/*.cpp", "src/**/*.cxx",
                                                  "include/**/*.h", "include/**/*.hh", "include/**/*.hpp", "include/**/*.hxx"});
    mapping["manifestSourcesAreAuthoritative"] = true;
    if (const auto* native = member(raw, "native"))
        if (const auto* sources = member(*native, "sources")) mapping["declaredSources"] = without_secret_values(*sources);
    return mapping;
}

Json workspace_members(const Json& raw) {
    Json members = Json::array();
    const auto* workspace = member(raw, "workspace");
    if (!workspace) return members;
    if (workspace->is_array()) return *workspace;
    if (const auto* value = member(*workspace, "members")) return *value;
    return members;
}

} // namespace

Json project_configuration(const Path& root, const Json& request) {
    const Json raw = read_manifest(root);
    const bool workspace = raw.contains("workspace");
    const Path normalized_root = root.lexically_normal();

    Json project = Json::object();
    if (workspace) {
        project["kind"] = "workspace";
        project["members"] = workspace_members(raw);
        if (const auto* p = member(raw, "project")) project["metadata"] = select_fields(*p, {"name", "version", "description"});
    } else {
        project["kind"] = "project";
        if (const auto* package = member(raw, "package")) project["metadata"] = without_secret_values(*package);
        else if (const auto* legacy = member(raw, "project")) project["metadata"] = without_secret_values(*legacy);
        else project["metadata"] = Json::object();
        project["targets"] = named_targets(raw);
        if (const auto* deps = member(raw, "dependencies")) project["dependencies"] = without_secret_values(*deps);
    }

    Json compile_contexts = Json::object();
    compile_contexts["database"] = Json::array({".cx/compile_commands.json", "compile_commands.json"});
    compile_contexts["targets"] = workspace ? Json::array() : named_targets(raw);
    compile_contexts["toolchains"] = Json::object();
    if (const auto* toolchains = member(raw, "toolchains"))
        compile_contexts["toolchains"] = without_secret_values(*toolchains);
    if (const auto* toolchain = member(raw, "toolchain"))
        compile_contexts["defaultToolchain"] = without_secret_values(*toolchain);
    compile_contexts["native"] = Json{{"declared", raw.contains("native")}, {"sourceMapping", source_mapping(raw)}};
    if (const auto* native = member(raw, "native")) compile_contexts["native"]["configuration"] = without_secret_values(*native);
    Json selected = Json::object();
    for (const char* key : {"target", "profile"})
        if (request.is_object() && request.contains(key) && request[key].is_string()) selected[key] = request[key];
    compile_contexts["selected"] = selected;
    compile_contexts["selectionEvaluated"] = false;

    Json debug = Json::object();
    if (const auto* profiles = member(raw, "profiles")) {
        if (profiles->is_object()) {
            for (auto it = profiles->begin(); it != profiles->end(); ++it) {
                const auto* kind = member(it.value(), "kind");
                if (it.key() == "debug" || (kind && kind->is_string() && kind->get<std::string>() == "debug"))
                    debug[it.key()] = without_secret_values(it.value());
            }
        }
    }
    if (const auto* profiles = member(raw, "debug")) debug["default"] = without_secret_values(*profiles);

    Json language = Json{{"id", "cpp"}, {"standard", "c++23"}, {"sourceMapping", source_mapping(raw)}};
    if (const auto* package = member(raw, "package"))
        if (const auto* standard = member(*package, "cpp"); standard && standard->is_number_integer())
            language["standard"] = "c++" + std::to_string(standard->get<int>());
    Json provider_requirements = Json{
        {"protocol", "cx-editor-facts/1"},
        {"requiredFacts", Json::array({"document versions", "symbols", "diagnostics", "provider supplied types"})},
        {"capabilities", Json{{"regexSourceMapping", true}, {"nativeSourceMapping", true}, {"compileDatabase", true}}}
    };
    Json limitations = Json::array({
        "Configuration is read from the declared cx.toml only; no compiler planning or execution occurs.",
        "Workspace members are reported as references and are not recursively opened.",
        "Compile database paths are suggestions and are not read or created.",
        "Toolchain and dependency declarations are metadata; availability is not verified.",
        "Environment values whose names indicate secrets are redacted."
    });

    return Json{
        {"format", "cx-editor-project/1"},
        {"root", u8(normalized_root)},
        {"project", project},
        {"language", language},
        {"providerRequirements", provider_requirements},
        {"compileContexts", compile_contexts},
        {"debug", debug},
        {"limitations", limitations}
    };
}

} // namespace cx::editor
