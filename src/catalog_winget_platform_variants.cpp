// SPDX-License-Identifier: Apache-2.0
#include "catalog_winget_platform_variants.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

string string_value(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

Json array_value(const Json& object, const char* key) {
    if (!object.is_object()) return Json::array();
    const auto it = object.find(key);
    return it != object.end() && it->is_array() ? *it : Json::array();
}

Json normalize_dependencies(const Json& installer) {
    Json result = Json::array();
    const auto dependencies = installer.find("Dependencies");
    if (dependencies == installer.end() || !dependencies->is_object()) return result;

    for (const auto& dependency : array_value(*dependencies, "PackageDependencies")) {
        const auto identifier = string_value(dependency, "PackageIdentifier");
        if (identifier.empty()) continue;

        Json edge = {{"name", identifier}, {"role", "runtime"}};
        const auto minimum = string_value(dependency, "MinimumVersion");
        if (!minimum.empty()) edge["version"] = ">=" + minimum;
        result.push_back(std::move(edge));
    }

    std::sort(result.begin(), result.end(), [](const Json& left, const Json& right) {
        return left.dump() < right.dump();
    });
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

} // namespace

Json normalize_winget_platform_variants(const Json& installers,
                                        const string& package_identifier,
                                        const string& package_version) {
    Json result = Json::array();
    if (!installers.is_array()) return result;

    for (const auto& installer : installers) {
        if (!installer.is_object()) continue;
        Json platform = string_value(installer, "Platform");
        if (installer.contains("Platform") && installer.at("Platform").is_array()) {
            platform = Json::array();
            for (const auto& value : installer.at("Platform"))
                if (value.is_string() && !value.get_ref<const string&>().empty()) platform.push_back(value);
        }
        result.push_back({
            {"packageIdentifier", package_identifier},
            {"packageVersion", package_version},
            {"platform", platform},
            {"architecture", string_value(installer, "Architecture")},
            {"scope", string_value(installer, "Scope")},
            {"installerType", string_value(installer, "InstallerType")},
            {"dependencies", normalize_dependencies(installer)},
            {"installer", installer}
        });
    }
    return result;
}

} // namespace cx::upstream_native
