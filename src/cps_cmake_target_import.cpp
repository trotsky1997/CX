// SPDX-License-Identifier: Apache-2.0
#include "cps_cmake_target_import.hpp"

#include <algorithm>
#include <set>

namespace cx::cps {
namespace {

Error import_error(const string& message, const Path& source = {}) {
    return Error{"cmake_target_import", message, source};
}

bool ascii_alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
bool ascii_digit(char c) { return c >= '0' && c <= '9'; }
bool target_name(const string& s) {
    if (s.empty() || !(ascii_alpha(s[0]) || s[0] == '_')) return false;
    return std::all_of(s.begin(), s.end(), [](char c) {
        return ascii_alpha(c) || ascii_digit(c) || c == '_' || c == ':' ||
               c == '.' || c == '+' || c == '-';
    });
}
string upper_config(string s) {
    for (auto& c : s) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return s;
}
bool config_name(const string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return ascii_alpha(c) || ascii_digit(c) || c == '_';
    });
}
// CMake lists and generator expressions have their own syntax even inside
// bracket arguments. Reject values that would change their meaning.
bool literal_value(const string& s) {
    return std::none_of(s.begin(), s.end(), [](char c) {
        return c == '\0' || c == '\n' || c == '\r' || c == ';' || c == '$' ||
               c == '>' || c == '\\';
    });
}
string bracket(const string& s) {
    string eq;
    while (s.find("]" + eq + "]") != string::npos) eq += '=';
    return "[" + eq + "[" + s + "]" + eq + "]";
}

const char* cmake_type(CMakeImportType type) {
    switch (type) {
    case CMakeImportType::interface_library: return "INTERFACE";
    case CMakeImportType::static_library: return "STATIC";
    case CMakeImportType::shared_library: return "SHARED";
    case CMakeImportType::module_library: return "MODULE";
    case CMakeImportType::unknown_library: return "UNKNOWN";
    case CMakeImportType::executable: return "";
    }
    return nullptr;
}

Result<CMakeImportType> component_type(const Json& attrs, const Path& source) {
    if (!attrs.is_object() || !attrs.contains("type") || !attrs.at("type").is_string())
        return std::unexpected(import_error("Component has no string type", source));
    const string t = attrs.at("type").get<string>();
    if (t == "interface") return CMakeImportType::interface_library;
    if (t == "archive") return CMakeImportType::static_library;
    if (t == "dylib") return CMakeImportType::shared_library;
    if (t == "module") return CMakeImportType::module_library;
    if (t == "unknown") return CMakeImportType::unknown_library;
    if (t == "executable") return CMakeImportType::executable;
    return std::unexpected(import_error("Unsupported component type: " + t, source));
}

Result<string> component_path(const Package& p, const Json& attrs, const char* key) {
    if (!attrs.contains(key)) return string{};
    if (!attrs.at(key).is_string())
        return std::unexpected(import_error(string(key) + " must be a string", p.descriptor));
    const auto spelling = attrs.at(key).get<string>();
    if (spelling.empty()) return std::unexpected(import_error(string(key) + " is empty", p.descriptor));
    auto path = expand_path(p, spelling);
    if (!path) return std::unexpected(path.error());
    return path->generic_string();
}

bool unsupported_usage(const Usage& u) {
    return !u.embeds.empty() || !u.link_features.empty() || !u.link_languages.empty() ||
           !u.runtime_files.empty() || !u.tools.empty() || !u.module_metadata.empty();
}

Result<bool> append_property(string& out, const string& target, const string& property,
                             const Strings& values, const string& config = {}) {
    for (const auto& value : values) {
        if (value.empty() || !literal_value(value))
            return std::unexpected(import_error("Unsupported value for " + property));
        string rendered = value;
        if (!config.empty()) rendered = "$<$<CONFIG:" + config + ">:" + value + ">";
        out += "set_property(TARGET " + target + " APPEND PROPERTY " + property + " " + bracket(rendered) + ")\n";
    }
    return true;
}

} // namespace

Result<CMakeTargetImport> cmake_target_import(
    const Package& p, const std::vector<SelectedComponent>& selections, const string& target,
    const string& language, bool windows, const CMakeDependencyTargets& dependencies) {
    if (!target_name(target) || selections.empty())
        return std::unexpected(import_error("Invalid target name or empty selections", p.descriptor));
    std::set<string> names;
    for (const auto& [from, to] : dependencies) {
        if (from.empty() || !target_name(to) || !names.insert(from).second)
            return std::unexpected(import_error("Invalid or duplicate dependency mapping", p.descriptor));
    }
    CMakeTargetImport result;
    result.target = target;
    bool first = true;
    const string component = selections.front().name;
    for (const auto& selected : selections) {
        if (selected.name != component || !selected.attributes.is_object())
            return std::unexpected(import_error("Selections must describe the same component", p.descriptor));
        auto type = component_type(selected.attributes, p.descriptor);
        if (!type) return std::unexpected(type.error());
        if (!first && result.type != *type)
            return std::unexpected(import_error("Component type differs by configuration", p.descriptor));
        result.type = *type;
        first = false;
        CMakeImportConfiguration config;
        config.configuration = selected.configuration;
        auto location = component_path(p, selected.attributes, "location");
        if (!location) return std::unexpected(location.error());
        auto implib = component_path(p, selected.attributes, "link_location");
        if (!implib) return std::unexpected(implib.error());
        config.location = *location;
        config.implib = *implib;
        auto usage = component_usage(p, selected, language, windows);
        if (!usage) return std::unexpected(usage.error());
        config.usage = std::move(*usage);
        const auto own_artifact = [&](const string& value) { return !value.empty() && (value == config.location || value == config.implib); };
        std::erase_if(config.usage.link_libraries, own_artifact);
        std::erase_if(config.usage.runtime_files, own_artifact);
        std::erase_if(config.usage.tools, own_artifact);
        for (auto& lib : config.usage.link_libraries) {
            auto found = std::find_if(dependencies.begin(), dependencies.end(),
                [&](const auto& entry) { return entry.first == lib; });
            if (found != dependencies.end()) lib = found->second;
            else if (lib.find("::") != string::npos)
                return std::unexpected(import_error("Unmapped dependency: " + lib, p.descriptor));
        }
        result.configurations.push_back(std::move(config));
    }
    // Validate the descriptor with the same rules used by the emitter.
    auto emitted = cmake_target_import_file({result});
    if (!emitted) return std::unexpected(emitted.error());
    return result;
}

Result<string> cmake_target_import_file(const std::vector<CMakeTargetImport>& targets) {
    string out = "# Generated CMake imported targets\n";
    std::set<string> target_names;
    for (const auto& target : targets) {
        if (!target_name(target.target) || !target_names.insert(target.target).second || target.configurations.empty())
            return std::unexpected(import_error("Invalid or duplicate target, or missing configurations"));
        const char* type = cmake_type(target.type);
        if (!type) return std::unexpected(import_error("Invalid import type"));
        out += "if(NOT TARGET " + target.target + ")\n";
        if (target.type == CMakeImportType::executable)
            out += "  add_executable(" + target.target + " IMPORTED)\n";
        else
            out += "  add_library(" + target.target + " " + type + " IMPORTED)\n";
        std::set<string> configs;
        const bool unconfigured = target.configurations.front().configuration.empty();
        if (unconfigured && target.configurations.size() != 1)
            return std::unexpected(import_error("Unspecified configuration must be the only configuration"));
        for (const auto& c : target.configurations) {
            const string upper = upper_config(c.configuration);
            if (!unconfigured && (!config_name(c.configuration) || !configs.insert(upper).second))
                return std::unexpected(import_error("Invalid or duplicate configuration"));
            if (target.type == CMakeImportType::interface_library) {
                if (!c.location.empty() || !c.implib.empty())
                    return std::unexpected(import_error("Interface target cannot have a binary location"));
            } else if (c.location.empty()) {
                return std::unexpected(import_error("Binary target requires an imported location"));
            }
            if (!c.implib.empty() && target.type != CMakeImportType::shared_library &&
                target.type != CMakeImportType::unknown_library)
                return std::unexpected(import_error("Import library is unsupported for this target type"));
            if (unsupported_usage(c.usage))
                return std::unexpected(import_error("Usage contains fields without a CMake target mapping"));
            const string suffix = unconfigured ? "" : "_" + upper;
            if (!unconfigured && target.type != CMakeImportType::interface_library)
                out += "  set_property(TARGET " + target.target + " APPEND PROPERTY IMPORTED_CONFIGURATIONS " + bracket(upper) + ")\n";
            auto binary_property = [&](const string& key, const string& value) -> Result<bool> {
                if (value.empty()) return true;
                if (!literal_value(value) || !Path(value).is_absolute())
                    return std::unexpected(import_error("Expected an absolute path for " + key));
                out += "  set_property(TARGET " + target.target + " PROPERTY " + key + suffix + " " + bracket(value) + ")\n";
                return true;
            };
            auto loc = binary_property("IMPORTED_LOCATION", c.location);
            if (!loc) return std::unexpected(loc.error());
            auto imp = binary_property("IMPORTED_IMPLIB", c.implib);
            if (!imp) return std::unexpected(imp.error());
            const auto& u = c.usage;
            const std::pair<const char*, const Strings*> properties[] = {
                {"INTERFACE_INCLUDE_DIRECTORIES", &u.includes},
                {"INTERFACE_COMPILE_DEFINITIONS", &u.definitions},
                {"INTERFACE_COMPILE_OPTIONS", &u.compile_flags},
                {"INTERFACE_COMPILE_FEATURES", &u.compile_features},
                {"INTERFACE_LINK_LIBRARIES", &u.link_libraries},
                {"INTERFACE_LINK_OPTIONS", &u.link_flags}
            };
            for (const auto& [property, values] : properties) {
                auto added = append_property(out, target.target, property, *values, c.configuration);
                if (!added) return std::unexpected(added.error());
            }
        }
        out += "endif()\n";
    }
    return out;
}

} // namespace cx::cps
