// SPDX-License-Identifier: Apache-2.0
#include "catalog_winget_manifest_family.hpp"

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

Json object_value(const Json& object, const char* key) {
    if (!object.is_object()) return Json::object();
    const auto it = object.find(key);
    return it != object.end() && it->is_object() ? *it : Json::object();
}

Json array_value(const Json& object, const char* key) {
    if (!object.is_object()) return Json::array();
    const auto it = object.find(key);
    return it != object.end() && it->is_array() ? *it : Json::array();
}

void add_missing(Json& missing, const Json& object, const char* key,
                 const char* code, const char* description, bool expect_object) {
    const auto it = object.is_object() ? object.find(key) : Json::const_iterator{};
    const bool present = object.is_object() && it != object.end();
    const bool valid = present && (expect_object ? it->is_object() : it->is_array());
    if (!valid) missing.push_back({{"part", key}, {"code", code}, {"message", description}});
}

Json locale_entry(const Json& locale, const string& tag, bool is_default) {
    Json result = object_value(locale, "");
    if (!locale.is_object()) result = Json::object();
    result["locale"] = tag;
    result["default"] = is_default;
    // Preserve the entire source payload, including keys not currently
    // projected into normalized metadata.
    result["source"] = locale;
    return result;
}

bool locale_less(const Json& a, const Json& b) {
    const auto left = string_value(a, "locale");
    const auto right = string_value(b, "locale");
    if (left != right) return left < right;
    return a.dump() < b.dump();
}

} // namespace

Json normalize_winget_manifest_family(const Json& family) {
    const Json version_part = object_value(family, "version");
    const Json default_locale = object_value(family, "defaultLocale");
    const Json installers = array_value(family, "installers");
    const Json locales_input = array_value(family, "locales");

    const string package_identifier = string_value(version_part, "PackageIdentifier");
    const string package_version = string_value(version_part, "PackageVersion");

    Json locales = Json::array();
    const string default_tag = string_value(default_locale, "PackageLocale");
    if (!default_tag.empty()) locales.push_back(locale_entry(default_locale, default_tag, true));

    for (const auto& locale : locales_input) {
        if (!locale.is_object()) continue;
        const auto tag = string_value(locale, "PackageLocale");
        if (tag.empty()) continue;
        // Keep repeated locale documents: separate family members can carry
        // distinct metadata, and collapsing them would lose source material.
        locales.push_back(locale_entry(locale, tag, false));
    }
    std::sort(locales.begin(), locales.end(), locale_less);

    Json variants = normalize_winget_platform_variants(installers,
                                                       package_identifier,
                                                       package_version);
    // A stable order makes the normalized family suitable for comparisons and
    // reproducible local snapshot exports while preserving duplicate variants.
    std::sort(variants.begin(), variants.end(), [](const Json& a, const Json& b) {
        const auto ak = std::make_tuple(string_value(a, "packageIdentifier"),
                                        string_value(a, "packageVersion"),
                                        string_value(a, "architecture"),
                                        string_value(a, "installerType"),
                                        string_value(a, "scope"), a.dump());
        const auto bk = std::make_tuple(string_value(b, "packageIdentifier"),
                                        string_value(b, "packageVersion"),
                                        string_value(b, "architecture"),
                                        string_value(b, "installerType"),
                                        string_value(b, "scope"), b.dump());
        return ak < bk;
    });

    Json missing = Json::array();
    add_missing(missing, family, "version", "missing-version",
                "version manifest material is absent or is not an object", true);
    add_missing(missing, family, "defaultLocale", "missing-default-locale",
                "defaultLocale manifest material is absent or is not an object", true);
    add_missing(missing, family, "installers", "missing-installers",
                "installer manifest material is absent or is not an array", false);
    add_missing(missing, family, "locales", "missing-locales",
                "locale manifest material is absent or is not an array", false);
    if (version_part.is_object() && package_identifier.empty())
        missing.push_back({{"part", "version.PackageIdentifier"}, {"code", "missing-package-identifier"},
                           {"message", "PackageIdentifier is absent or is not a string"}});
    if (version_part.is_object() && package_version.empty())
        missing.push_back({{"part", "version.PackageVersion"}, {"code", "missing-package-version"},
                           {"message", "PackageVersion is absent or is not a string"}});
    if (default_locale.is_object() && default_tag.empty())
        missing.push_back({{"part", "defaultLocale.PackageLocale"}, {"code", "missing-default-locale-tag"},
                           {"message", "PackageLocale is absent or is not a string"}});

    return {{"packageIdentifier", package_identifier},
            {"packageVersion", package_version},
            {"identity", {{"packageIdentifier", package_identifier},
                          {"packageVersion", package_version}}},
            {"locales", std::move(locales)},
            {"variants", std::move(variants)},
            {"missing", std::move(missing)}};
}

} // namespace cx::upstream_native
