// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

namespace cx::cps {
namespace {
Error error(const Package& package, string message) {
    return {"cps-usage", std::move(message), package.descriptor};
}

Result<Strings> list(const Package& package, const Json& value, const char* key) {
    Strings result;
    if (value.is_null()) return result;
    if (!value.is_array()) return std::unexpected(error(package, string(key) + " must be a list"));
    for (const auto& entry : value) {
        if (!entry.is_string()) return std::unexpected(error(package, string(key) + " entries must be strings"));
        result.push_back(entry.get<string>());
    }
    return result;
}

Result<Strings> language_list(const Package& package, const Json& attributes,
                              const char* key, const string& language, bool languages) {
    const auto found = attributes.find(key);
    if (found == attributes.end() || found->is_null()) return Strings{};
    if (!languages || !found->is_object()) return list(package, *found, key);
    Strings result;
    for (const auto& selected : {string("*"), language}) {
        const auto part = found->find(selected);
        if (part == found->end() || part->is_null()) continue;
        auto values = list(package, *part, key);
        if (!values) return std::unexpected(values.error());
        result.insert(result.end(), values->begin(), values->end());
    }
    return result;
}

Result<void> append(const Package& package, const Json& attrs, const char* key,
                    const string& language, Strings& destination, bool languages = false,
                    bool paths = false) {
    auto values = language_list(package, attrs, key, language, languages);
    if (!values) return std::unexpected(values.error());
    for (auto& value : *values) {
        if (paths) {
            auto expanded = expand_path(package, value);
            if (!expanded) return std::unexpected(expanded.error());
            destination.push_back(u8(*expanded));
        } else {
            destination.push_back(std::move(value));
        }
    }
    return {};
}

Result<void> definitions(const Package& package, const Json& attrs, const string& lang,
                         Strings& destination) {
    const auto found = attrs.find("definitions");
    if (found == attrs.end() || found->is_null()) return {};
    if (!found->is_object()) return std::unexpected(error(package, "definitions must be a language map"));
    std::map<string, Json> selected;
    for (const auto& key : {string("*"), lang}) {
        const auto scope = found->find(key);
        if (scope == found->end() || scope->is_null()) continue;
        if (!scope->is_object()) return std::unexpected(error(package, "definitions language entry must be a map"));
        for (auto it = scope->begin(); it != scope->end(); ++it) {
            if (it.key().empty() || (!it.value().is_string() && !it.value().is_null()))
                return std::unexpected(error(package, "definition requires a name and optional string value"));
            selected[it.key()] = it.value();
        }
    }
    for (const auto& [name, value] : selected)
        destination.push_back(value.is_null() ? name : name + "=" + value.get<string>());
    return {};
}

Result<void> artifact_path(const Package& package, const Json& attrs, const char* key,
                           Strings& destination, bool required = false) {
    const auto found = attrs.find(key);
    if (found == attrs.end() || found->is_null()) {
        if (required) return std::unexpected(error(package, string("missing component ") + key));
        return {};
    }
    const Json* spelling = &*found;
    if (string(key) == "cpp_module_metadata" && found->is_object()) {
        if (!found->contains("path")) return std::unexpected(error(package, "cpp_module_metadata object requires path"));
        spelling = &found->at("path");
    }
    if (!spelling->is_string()) return std::unexpected(error(package, string(key) +
        (string(key) == "cpp_module_metadata" ? " must be a path or explicit metadata object" : " must be a path")));
    auto expanded = expand_path(package, spelling->get<string>());
    if (!expanded) return std::unexpected(expanded.error());
    destination.push_back(u8(*expanded));
    return {};
}
} // namespace

Result<Usage> component_usage(const Package& package, const SelectedComponent& component,
                               const string& language, bool windows) {
    Usage usage;
    const auto& attrs = component.attributes;
    if (!attrs.is_object()) return std::unexpected(error(package, "component is not an object"));
    struct Field { const char* name; Strings* destination; bool language; bool paths; };
    for (const auto& field : {
        Field{"includes", &usage.includes, true, true},
        Field{"embeds", &usage.embeds, true, true},
        Field{"compile_flags", &usage.compile_flags, true, false},
        Field{"compile_features", &usage.compile_features, false, false},
        Field{"link_flags", &usage.link_flags, false, false},
        Field{"link_features", &usage.link_features, false, false},
        Field{"link_libraries", &usage.link_libraries, false, true},
        Field{"link_languages", &usage.link_languages, false, false}}) {
        auto added = append(package, attrs, field.name, language, *field.destination, field.language, field.paths);
        if (!added) return std::unexpected(added.error());
    }
    auto defs = definitions(package, attrs, language, usage.definitions);
    if (!defs) return std::unexpected(defs.error());
    const auto type = attrs.value("type", string{});
    Result<void> artifact;
    if (type == "archive") {
        artifact = artifact_path(package, attrs, "location", usage.link_libraries, true);
        if (usage.link_languages.empty()) usage.link_languages.push_back("c");
    } else if (type == "dylib") {
        artifact = artifact_path(package, attrs, "location", usage.runtime_files, true);
        if (!artifact) return std::unexpected(artifact.error());
        const char* link_key = attrs.contains("link_location") && !attrs.at("link_location").is_null()
            ? "link_location" : "location";
        if (windows && string(link_key) == "location")
            return std::unexpected(error(package, "Windows dylib requires link_location for its import library"));
        artifact = artifact_path(package, attrs, link_key, usage.link_libraries, true);
    } else if (type == "module") {
        artifact = artifact_path(package, attrs, "location", usage.runtime_files, true);
    } else if (type == "executable") {
        artifact = artifact_path(package, attrs, "location", usage.tools, true);
    } else if (type != "interface" && type != "symbolic") {
        return std::unexpected(error(package, "unsupported C/C++ component type: " + type));
    }
    if (!artifact) return std::unexpected(artifact.error());
    auto meta = artifact_path(package, attrs, "cpp_module_metadata", usage.module_metadata);
    if (!meta) return std::unexpected(meta.error());
    return usage;
}

} // namespace cx::cps
