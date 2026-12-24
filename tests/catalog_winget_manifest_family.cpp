// SPDX-License-Identifier: Apache-2.0
#include "catalog_winget_manifest_family.hpp"

#include <cassert>

using cx::Json;
using cx::upstream_native::normalize_winget_manifest_family;

int main() {
    const Json family = {
        {"version", {{"PackageIdentifier", "Example.Tool"},
                      {"PackageVersion", "4.2.0"}}},
        {"defaultLocale", {{"PackageLocale", "en-US"},
                            {"Publisher", "Example Org"},
                            {"PackageName", "Example Tool"},
                            {"ShortDescription", "Default description"}}},
        {"installers", Json::array({
            {{"Architecture", "x64"}, {"InstallerType", "msi"},
             {"Scope", "machine"}, {"InstallerUrl", "file:///local/x64.msi"},
             {"Dependencies", {{"PackageDependencies", Json::array({
                 {{"PackageIdentifier", "Example.Runtime"}, {"MinimumVersion", "2.0"}}
             })}}}},
            {{"Architecture", "arm64"}, {"InstallerType", "msi"},
             {"Scope", "machine"}, {"InstallerUrl", "file:///local/arm64.msi"}},
            {{"Architecture", "x64"}, {"InstallerType", "exe"},
             {"Scope", "user"}, {"InstallerUrl", "file:///local/x64-user.exe"}}
        })},
        {"locales", Json::array({
            {{"PackageLocale", "fr-FR"}, {"PackageName", "Outil Exemple"},
             {"Publisher", "Organisation Exemple"}},
            {{"PackageLocale", "ja-JP"}, {"PackageName", "サンプル ツール"}}
        })}
    };

    const auto normalized = normalize_winget_manifest_family(family);
    assert(normalized.at("identity").at("packageIdentifier") == "Example.Tool");
    assert(normalized.at("identity").at("packageVersion") == "4.2.0");
    assert(normalized.at("locales").size() == 3);
    assert(normalized.at("variants").size() == 3);

    bool saw_x64 = false;
    bool saw_arm64 = false;
    bool saw_x64_exe_user = false;
    bool saw_dependency = false;
    for (const auto& variant : normalized.at("variants")) {
        assert(variant.at("packageIdentifier") == "Example.Tool");
        assert(variant.at("packageVersion") == "4.2.0");
        assert(variant.at("installer").is_object());
        if (variant.at("architecture") == "x64" && variant.at("installerType") == "msi") {
            saw_x64 = true;
            assert(variant.at("dependencies").size() == 1);
            assert(variant.at("dependencies").at(0).at("name") == "Example.Runtime");
            assert(variant.at("dependencies").at(0).at("version") == ">=2.0");
            saw_dependency = true;
        }
        if (variant.at("architecture") == "arm64") saw_arm64 = true;
        if (variant.at("architecture") == "x64" && variant.at("installerType") == "exe" &&
            variant.at("scope") == "user") saw_x64_exe_user = true;
    }
    assert(saw_x64 && saw_arm64 && saw_x64_exe_user && saw_dependency);
    assert(normalized.at("missing").empty());

    const auto incomplete = normalize_winget_manifest_family(Json::object());
    assert(incomplete.at("variants").empty());
    assert(incomplete.at("locales").empty());
    assert(incomplete.at("missing").size() == 4);
    assert(incomplete.at("packageIdentifier").empty());
    assert(incomplete.at("packageVersion").empty());
    return 0;
}
