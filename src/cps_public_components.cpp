// SPDX-License-Identifier: Apache-2.0
#include "cps_public_components.hpp"

#include <set>

namespace cx::cps {
namespace {

Result<Json> fail(const string& message) {
    return std::unexpected(Error{"cps-public-components", message, {}});
}

bool nonempty_string(const Json& v) {
    return v.is_string() && !v.get_ref<const string&>().empty();
}

bool relative_path(const string& p) {
    if (p.empty() || p.front() == '/' || p.front() == '\\' ||
        p.find(':') != string::npos || p.find('@') != string::npos ||
        p.find('\0') != string::npos || p.find_first_of("\r\n") != string::npos) return false;
    std::size_t start = 0;
    while (start < p.size()) {
        const auto end = p.find_first_of("/\\", start);
        const auto part = p.substr(start, end == string::npos ? string::npos : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == string::npos) return true;
        start = end + 1;
    }
    return false;
}

string installed_spelling(string p) {
    for (auto& c : p) if (c == '\\') c = '/';
    return "@prefix@/" + p;
}

bool string_array(const Json& v) {
    if (!v.is_array()) return false;
    for (const auto& x : v) if (!x.is_string()) return false;
    return true;
}

} // namespace

Result<Json> public_components(const Json& manifest, const Json& installation) {
    if (!manifest.is_object() || !installation.is_object() ||
        !manifest.contains("package") || !manifest.at("package").is_object() ||
        !manifest.contains("native") || !manifest.at("native").is_object())
        return fail("Expected package and native manifest objects and an installation mapping");

    const auto& package = manifest.at("package");
    const auto& native = manifest.at("native");
    if (!package.contains("name") || !nonempty_string(package.at("name")) ||
        !native.contains("kind") || !nonempty_string(native.at("kind")))
        return fail("Package name and native kind are required");
    const auto name = package.at("name").get<string>();
    if (name.find_first_of(":/\\@") != string::npos)
        return fail("Package name cannot be used as a CPS component name");
    const auto kind = native.at("kind").get<string>();
    string type;
    if (kind == "static") type = "archive";
    else if (kind == "shared") type = "dylib";
    else if (kind == "executable" || kind == "app" || kind == "tool") type = "executable";
    else if (kind == "interface") type = "interface";
    else return fail("Unsupported native kind: " + kind);

    Json component = {{"type", type}};
    if (type != "interface") {
        if (!installation.contains("installedPath") || !nonempty_string(installation.at("installedPath")) ||
            !relative_path(installation.at("installedPath").get<string>()))
            return fail("Binary components require an explicit relative installedPath");
        component["location"] = installed_spelling(installation.at("installedPath").get<string>());
    }
    if (installation.contains("linkPath")) {
        if (type != "dylib" || !nonempty_string(installation.at("linkPath")) ||
            !relative_path(installation.at("linkPath").get<string>()))
            return fail("linkPath requires a shared component and a relative installed path");
        component["link_location"] = installed_spelling(installation.at("linkPath").get<string>());
    }

    // A native target is the component. Module interface entries identify source
    // files belonging to that target and never establish separate CPS components.
    if (native.contains("module-interfaces")) {
        const auto& modules = native.at("module-interfaces");
        if (!modules.is_object()) return fail("native.module-interfaces must be an object");
        for (auto it = modules.begin(); it != modules.end(); ++it) {
            if (!it.value().is_string()) return fail("Module visibility must be a string");
            const auto visibility = it.value().get<string>();
            if (visibility != "PUBLIC" && visibility != "PRIVATE" && visibility != "INTERFACE")
                return fail("Unsupported module visibility: " + visibility);
        }
    }
    if (installation.contains("moduleInterfaces")) {
        const auto& installed = installation.at("moduleInterfaces");
        const auto declared = native.value("module-interfaces", Json::object());
        const auto exported = package.value("exports", Json::array());
        if (!installed.is_object() || !exported.is_array()) return fail("moduleInterfaces requires explicit public source entries and package.exports");
        Json interfaces = Json::array(); std::set<string> names, paths;
        for (const auto& [source, entry] : installed.items()) {
            if (!declared.contains(source) || !declared.at(source).is_string() ||
                (declared.at(source) != "PUBLIC" && declared.at(source) != "INTERFACE"))
                return fail("Installed module source must name a declared PUBLIC/INTERFACE native module: " + source);
            if (!entry.is_object() || !entry.contains("name") || !nonempty_string(entry.at("name")) ||
                !entry.contains("installedPath") || !nonempty_string(entry.at("installedPath")) ||
                !relative_path(entry.at("installedPath").get<string>())) return fail("Module source mapping requires name and relative installedPath");
            const auto module = entry.at("name").get<string>();
            bool public_name = false; for (const auto& item : exported) if (item == module) public_name = true;
            if (!public_name || !names.insert(module).second || !paths.insert(entry.at("installedPath").get<string>()).second)
                return fail("Installed module names must be unique actual package.exports with distinct source deliveries: " + module);
            interfaces.push_back({{"name", module}, {"source", installed_spelling(entry.at("installedPath").get<string>())},
                {"visibility", declared.at(source)}, {"kind", "source"}, {"bmi", false}});
        }
        if (!interfaces.empty()) component["x_cx_module_interfaces"] = std::move(interfaces);
    }
    if (installation.contains("moduleMetadata")) {
        const auto& metadata = installation.at("moduleMetadata");
        if (!metadata.is_object() || !metadata.contains("path") || !nonempty_string(metadata.at("path")) ||
            !relative_path(metadata.at("path").get<string>()) || !metadata.contains("identity") || !metadata.at("identity").is_object())
            return fail("moduleMetadata requires a relative installed path and explicit identity");
        for (const auto* field : {"target", "compiler", "toolset", "crt", "configuration"})
            if (!metadata.at("identity").contains(field) || !nonempty_string(metadata.at("identity").at(field)))
                return fail(string("moduleMetadata identity lacks ") + field);
        component["cpp_module_metadata"] = {{"path", installed_spelling(metadata.at("path").get<string>())}, {"identity", metadata.at("identity")}};
    }

    const bool compile_usage=installation.value("exportCompileUsage",true);
    if(!compile_usage && type!="executable") return fail("Only executable/tool exports can suppress private compile usage");
    Json common = compile_usage?native.value("common", Json::object()):Json::object();
    if (!common.is_object()) return fail("native.common must be an object");
    if (common.contains("includes")) {
        const auto& includes = common.at("includes");
        if (!string_array(includes)) return fail("native.common.includes must be a string array");
        Json paths = Json::array();
        std::set<string> seen;
        for (const auto& include : includes) {
            const auto source = include.get<string>();
            if (!installation.contains("includePaths") || !installation.at("includePaths").is_object() ||
                !installation.at("includePaths").contains(source))
                return fail("Missing installed include mapping for: " + source);
            const auto& mapped = installation.at("includePaths").at(source);
            if (!nonempty_string(mapped) || !relative_path(mapped.get<string>()))
                return fail("Invalid installed include mapping for: " + source);
            const auto spelling = installed_spelling(mapped.get<string>());
            if (seen.insert(spelling).second) paths.push_back(spelling);
        }
        if (!paths.empty()) component["includes"] = std::move(paths);
    }
    if (common.contains("defines")) {
        if (!string_array(common.at("defines"))) return fail("native.common.defines must be a string array");
        Json definitions = Json::object();
        for (const auto& definition : common.at("defines")) {
            const auto text = definition.get<string>();
            const auto equal = text.find('=');
            const auto name = text.substr(0, equal);
            if (name.empty() || name.find_first_of("\r\n") != string::npos || name.find('\0') != string::npos)
                return fail("native.common.defines requires a nonempty definition name");
            definitions[name] = equal == string::npos ? Json(nullptr) : Json(text.substr(equal+1));
        }
        component["definitions"] = {{"*", definitions}};
    }
    // These fields explicitly describe compiler and linker arguments. Preserve
    // their order and spelling without translating toolchain-specific options.
    for (const auto& [source, target] : {std::pair{"compile-flags", "compile_flags"},
                                         std::pair{"link-flags", "link_flags"}}) {
        if (common.contains(source)) {
            if (!string_array(common.at(source))) return fail(string("native.common.") + source + " must be a string array");
            component[target] = common.at(source);
        }
    }
    if (compile_usage && native.contains("link")) {
        if (!string_array(native.at("link"))) return fail("native.link must be a string array");
        if (!component.contains("link_flags")) component["link_flags"] = Json::array();
        for (const auto& flag : native.at("link")) component["link_flags"].push_back(flag);
    }

    // Public dependency declarations require an explicit CPS reference mapping.
    // Private dependencies and source paths are never exported.
    Json package_requirements = Json::object();
    if (manifest.contains("dependencies")) {
        const auto& deps = manifest.at("dependencies");
        if (!deps.is_object()) return fail("dependencies must be an object");
        Json references = Json::array();
        std::set<string> seen;
        for (auto it = deps.begin(); it != deps.end(); ++it) {
            if (!it.value().is_object() || !it.value().contains("visibility") ||
                !it.value().at("visibility").is_string())
                return fail("Dependency visibility must be explicit: " + it.key());
            const auto visibility = it.value().at("visibility").get<string>();
            if (visibility == "PRIVATE") continue;
            if (visibility != "PUBLIC" && visibility != "INTERFACE")
                return fail("Unsupported dependency visibility: " + visibility);
            if (!installation.contains("dependencyReferences") || !installation.at("dependencyReferences").is_object() ||
                !installation.at("dependencyReferences").contains(it.key()) ||
                !nonempty_string(installation.at("dependencyReferences").at(it.key())))
                return fail("Missing CPS dependency reference for: " + it.key());
            const auto ref = installation.at("dependencyReferences").at(it.key()).get<string>();
            auto parsed = parse_component(ref,name,installation.value("configuration",string{}));
            if (!parsed) return std::unexpected(parsed.error());
            if (seen.insert(ref).second) references.push_back(ref);
            if (parsed->package != name) {
                auto& requirement = package_requirements[parsed->package];
                if (requirement.is_null()) {
                    requirement = Json::object();
                    if (installation.contains("dependencyRequirements")) {
                        const auto& supplied = installation.at("dependencyRequirements");
                        if (!supplied.is_object()) return fail("dependencyRequirements must be an object");
                        if (supplied.contains(parsed->package)) {
                            if (!supplied.at(parsed->package).is_object()) return fail("dependencyRequirements entry must be an object");
                            requirement = supplied.at(parsed->package);
                        }
                    }
                }
                if (!parsed->component.empty()) {
                    if (!requirement.contains("components")) requirement["components"] = Json::array();
                    if (!string_array(requirement.at("components"))) return fail("dependencyRequirements components must be a string array");
                    bool present = false;
                    for (const auto& item : requirement.at("components")) if (item == parsed->component) present = true;
                    if (!present) requirement["components"].push_back(parsed->component);
                }
            }
        }
        if (!references.empty()) component["requires"] = std::move(references);
    }

    Json description = {{"name", name}, {"components", {{name, component}}},
                        {"default_components", Json::array({name})}};
    if (!package_requirements.empty()) description["requires"] = std::move(package_requirements);
    for (const auto* field : {"version", "license"}) {
        if (package.contains(field)) {
            if (!nonempty_string(package.at(field))) return fail(string("Invalid package ") + field);
            description[field] = package.at(field);
        }
    }
    for (const auto* field : {"prefix", "cps_path", "compat_version", "version_schema"}) {
        if (installation.contains(field)) {
            if (!nonempty_string(installation.at(field))) return fail(string("Invalid installation ") + field);
            description[field] = installation.at(field);
        }
    }
    return export_package(description);
}

} // namespace cx::cps
