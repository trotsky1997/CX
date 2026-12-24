// SPDX-License-Identifier: Apache-2.0
#include "cps_material.hpp"

#include <algorithm>

namespace cx::cps {
namespace {

Error failure(string code, string message) {
    return Error{std::move(code), std::move(message), {}};
}

string text(const Json& value, const char* key) {
    if (value.is_object() && value.contains(key) && value[key].is_string())
        return value[key].get<string>();
    return {};
}

Json package_identity(const Package& package) {
    return Json{{"name", package.name}, {"version", package.version},
                {"compat_version", package.compat_version},
                {"version_schema", package.version_schema},
                {"descriptor", u8(package.descriptor)},
                {"prefix", u8(package.prefix)}};
}

} // namespace

Result<Json> material_record(const Resolution& resolution,
                             const std::vector<Package>& packages,
                             std::string_view backend) {
    const string selected_backend(backend);
    if (selected_backend != "cxc" && selected_backend != "gnu" &&
        selected_backend != "msvc")
        return std::unexpected(failure("unsupported_backend",
                                       "backend must be cxc, gnu, or msvc"));
    if (!resolution.selected.is_array())
        return std::unexpected(failure("invalid_resolution",
                                       "resolution.selected must be an array"));

    Json selected = Json::array();
    for (const auto& item : resolution.selected) {
        if (!item.is_object())
            return std::unexpected(failure("invalid_selection",
                                           "selected entries must be objects"));
        const string package_name = text(item, "package");
        if (package_name.empty())
            return std::unexpected(failure("invalid_selection",
                                           "selected entry has no package identity"));
        const auto found = std::find_if(packages.begin(), packages.end(),
            [&](const Package& package) { return package.name == package_name &&
                   (!item.contains("version") || Json(package.version) == item["version"]) &&
                   (!item.contains("descriptor") || Json(u8(package.descriptor)) == item["descriptor"]); });
        if (found == packages.end())
            return std::unexpected(failure("missing_package",
                                           "selected package is absent from package metadata"));

        Json identity = package_identity(*found);
        identity["component"] = text(item, "component");
        identity["configuration"] = text(item, "configuration");
        if (item.contains("attributes")) identity["attributes"] = item["attributes"];
        else identity["attributes"] = Json::object();
        if (found->raw.is_object()) {
            for (const char* key : {"abi", "variant", "generated_free"})
                if (found->raw.contains(key)) identity[key] = found->raw[key];
        }
        selected.push_back(std::move(identity));
    }

    auto native = native_arguments(resolution.usage, selected_backend);
    if (!native) return std::unexpected(native.error());
    if (!native->is_object())
        return std::unexpected(failure("invalid_native_arguments",
                                       "native_arguments did not return an object"));

    // Keep the CPS usage categories intact as well as the selected backend's
    // native argument representation. This allows downstream nodes to retain
    // ordering and distinguish interface usage from linkable artifacts.
    Json usage = usage_json(resolution.usage);
    Json record{{"schema", "cx.material/1"},
                {"backend", selected_backend},
                {"selected", std::move(selected)},
                {"usage", std::move(usage)},
                {"native_arguments", std::move(*native)},
                {"generated_free", true}};
    record["interface"] = Json{{"includes", resolution.usage.includes},
                               {"definitions", resolution.usage.definitions},
                               {"compile_flags", resolution.usage.compile_flags},
                               {"compile_features", resolution.usage.compile_features}};
    record["link"] = Json{{"libraries", resolution.usage.link_libraries},
                           {"flags", resolution.usage.link_flags},
                           {"features", resolution.usage.link_features},
                           {"languages", resolution.usage.link_languages},
                           {"order_preserved", true}};
    record["artifacts"] = Json{{"embeds", resolution.usage.embeds},
                               {"runtime_files", resolution.usage.runtime_files}};
    record["exports"] = Json{{"tools", resolution.usage.tools},
                              {"module_metadata", resolution.usage.module_metadata}};
    return record;
}

} // namespace cx::cps
