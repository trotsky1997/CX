// SPDX-License-Identifier: Apache-2.0
#include "cps_lock.hpp"

namespace cx::cps {
namespace {
string path_text(const Path& path) { return path.string(); }

LockError failure(LockErrorCode code, const string& message) {
    return LockError{code, message};
}

bool string_field(const Json& j, const char* key, string& out) {
    if (!j.is_object() || !j.contains(key) || !j.at(key).is_string()) return false;
    out = j.at(key).get<string>();
    return true;
}

bool has_component(const Package& p, const string& component,
                   const string& configuration) {
    if (!p.configurations.empty() &&
        std::find(p.configurations.begin(), p.configurations.end(), configuration) ==
            p.configurations.end()) return false;
    if (component.empty()) return true;
    if (!p.components.is_object() || !p.components.contains(component)) return false;
    const Json& entry = p.components.at(component);
    if (entry.is_object() && entry.contains("configurations")) {
        const Json& configs = entry.at("configurations");
        if (configs.is_array() && !configs.empty()) {
            bool found = false;
            for (const auto& config : configs)
                if (config.is_string() && config.get<string>() == configuration) found = true;
            if (!found) return false;
        }
    }
    return true;
}
} // namespace

LockResult<std::vector<LockRecord>> make_lock_records(
    const std::vector<Package>& packages, const Resolution& resolution) {
    if (!resolution.selected.is_array())
        return std::unexpected(failure(LockErrorCode::invalid_record,
                                       "resolution.selected must be an array"));
    std::vector<LockRecord> records;
    for (const auto& selected : resolution.selected) {
        string name, component, configuration;
        if (!string_field(selected, "package", name) &&
            !string_field(selected, "name", name))
            return std::unexpected(failure(LockErrorCode::invalid_record,
                                           "selected row has no package name"));
        (void)string_field(selected, "component", component);
        (void)string_field(selected, "configuration", configuration);
        const Package* found = nullptr;
        for (const auto& package : packages) if (package.name == name) {
            if (found) return std::unexpected(failure(LockErrorCode::invalid_record,
                                                       "selected package name is ambiguous"));
            found = &package;
        }
        if (!found) return std::unexpected(failure(LockErrorCode::package_not_found,
                                                    "selected package was not provided"));
        records.push_back(LockRecord{path_text(found->descriptor), found->name,
            found->version, found->version_schema, component, configuration,
            found->platform, resolution.usage});
    }
    return records;
}

Json lock_record_json(const LockRecord& r) {
    return Json{{"descriptor", r.descriptor}, {"name", r.name},
        {"version", r.version}, {"version_schema", r.version_schema},
        {"component", r.component}, {"configuration", r.configuration},
        {"platform", r.platform}, {"usage", usage_json(r.usage)}};
}

LockResult<LockRecord> lock_record_from_json(const Json& j) {
    LockRecord r;
    if (!string_field(j, "descriptor", r.descriptor) ||
        !string_field(j, "name", r.name) || !string_field(j, "version", r.version) ||
        !string_field(j, "version_schema", r.version_schema) ||
        !string_field(j, "component", r.component) ||
        !string_field(j, "configuration", r.configuration) ||
        !j.is_object() || !j.contains("platform") || !j.at("platform").is_object() ||
        !j.contains("usage") || !j.at("usage").is_object())
        return std::unexpected(failure(LockErrorCode::invalid_record,
                                       "lock record has missing or invalid fields"));
    r.platform = j.at("platform");
    const Json& u = j.at("usage");
    auto read = [&](const char* key, Strings& out) -> bool {
        if (!u.contains(key) || !u.at(key).is_array()) return false;
        for (const auto& item : u.at(key)) {
            if (!item.is_string()) return false;
            out.push_back(item.get<string>());
        }
        return true;
    };
    if (!read("includes", r.usage.includes) || !read("embeds", r.usage.embeds) ||
        !read("definitions", r.usage.definitions) ||
        !read("compile_flags", r.usage.compile_flags) ||
        !read("compile_features", r.usage.compile_features) ||
        !read("link_libraries", r.usage.link_libraries) ||
        !read("link_flags", r.usage.link_flags) ||
        !read("link_features", r.usage.link_features) ||
        !read("link_languages", r.usage.link_languages) ||
        !read("runtime_files", r.usage.runtime_files) || !read("tools", r.usage.tools) ||
        !read("module_metadata", r.usage.module_metadata))
        return std::unexpected(failure(LockErrorCode::invalid_record,
                                       "lock usage fields must be string arrays"));
    return r;
}

LockResult<std::size_t> restore_lock_record(
    const LockRecord& r, const std::vector<Package>& packages) {
    const Package* named = nullptr;
    std::size_t named_index = 0;
    for (std::size_t i = 0; i < packages.size(); ++i) if (packages[i].name == r.name) {
        named = &packages[i]; named_index = i; break;
    }
    if (!named) return std::unexpected(failure(LockErrorCode::package_not_found,
                                                "locked package is not available"));
    if (named->version != r.version || named->version_schema != r.version_schema)
        return std::unexpected(failure(LockErrorCode::version_mismatch,
                                       "locked package version or schema differs"));
    if (!has_component(*named, r.component, r.configuration))
        return std::unexpected(failure(r.component.empty()
            ? LockErrorCode::configuration_mismatch : LockErrorCode::component_mismatch,
            "locked component or configuration is not available"));
    if (named->platform != r.platform)
        return std::unexpected(failure(LockErrorCode::platform_mismatch,
                                       "locked platform differs"));
    return named_index;
}

} // namespace cx::cps
