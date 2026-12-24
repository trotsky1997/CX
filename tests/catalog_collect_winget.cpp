// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

namespace cx::upstream_native::tests {

void catalog_collect_winget_fixture() {
    CollectionInput input;
    input.registry = "winget";
    input.snapshot = "fixture";
    input.documents = {
        {"manifests/a/acme.app/1.2.0/acme.app.yaml",
         "PackageIdentifier: Acme.App\nPackageVersion: 1.2.0\nDefaultLocale: en-US\nManifestType: version\nManifestVersion: 1.6.0\n"},
        {"manifests/a/acme.app/1.2.0/acme.app.installer.yaml",
         "PackageIdentifier: Acme.App\nPackageVersion: 1.2.0\nInstallerType: portable\nManifestType: installer\nManifestVersion: 1.6.0\nInstallers:\n  - Architecture: x64\n    Scope: user\n    InstallerUrl: https://example.invalid/app.zip\n    InstallerSha256: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n    Dependencies:\n      PackageDependencies:\n        - PackageIdentifier: Acme.Runtime\n          MinimumVersion: 2.0\n"},
        {"manifests/a/acme.app/1.2.0/acme.app.locale.en-US.yaml",
         "PackageIdentifier: Acme.App\nPackageVersion: 1.2.0\nPackageLocale: en-US\nPackageName: Acme App\nShortDescription: Fixture package\nManifestType: defaultLocale\nManifestVersion: 1.6.0\n"},
        {"manifests/a/acme.empty/3.0/acme.empty.yaml",
         "PackageIdentifier: Acme.Empty\nPackageVersion: 3.0\nPackageName: Empty\n"}
    };

    const auto result = collect_winget(input);
    assert(result.records.is_array());
    assert(result.records.size() == 2);
    bool saw_installer = false;
    bool saw_absent_file = false;
    for (const auto& record : result.records) {
        const auto& metadata = record.at("package").at("metadata");
        if (metadata.at("packageIdentifier") == "Acme.App") {
            saw_installer = metadata.at("installerFileStatus") == "present" &&
                            metadata.at("installerManifest") == "manifests/a/acme.app/1.2.0/acme.app.installer.yaml" &&
                            metadata.at("installers").size() == 1 &&
                            metadata.at("installers").at(0).at("InstallerUrl").is_string() &&
                            metadata.at("localeManifests").size() == 1 &&
                            record.at("package").at("dependencies").size() == 1;
        }
        if (metadata.at("packageIdentifier") == "Acme.Empty") {
            saw_absent_file = metadata.at("installerFileStatus") == "absent" &&
                              metadata.at("installerDeclarationsStatus") == "none";
        }
    }
    assert(saw_installer);
    assert(saw_absent_file);
}

void catalog_collect_winget_singleton_fixture() {
    CollectionInput input;
    input.registry = "winget";
    input.snapshot = "fixture";
    const string path = "manifests/a/Acme/Editor/2.0.0/Acme.Editor.yaml";
    input.documents = {
        {path,
         "PackageIdentifier: Acme.Editor\n"
         "PackageVersion: 2.0.0\n"
         "PackageLocale: en-US\n"
         "Publisher: Acme\n"
         "PackageName: Acme Editor\n"
         "License: MIT\n"
         "ShortDescription: A text editor\n"
         "InstallerType: portable\n"
         "Scope: user\n"
         "Installers:\n"
         "  - Architecture: x64\n"
         "    InstallerUrl: https://example.invalid/editor-x64.zip\n"
         "    InstallerSha256: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
         "    Dependencies:\n"
         "      PackageDependencies:\n"
         "        - PackageIdentifier: Acme.RuntimeX64\n"
         "          MinimumVersion: 2.0\n"
         "  - Architecture: arm64\n"
         "    InstallerUrl: https://example.invalid/editor-arm64.zip\n"
         "    InstallerSha256: bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\n"
         "    Dependencies:\n"
         "      PackageDependencies:\n"
         "        - PackageIdentifier: Acme.RuntimeArm64\n"
         "          MinimumVersion: 3.0\n"
         "ManifestType: singleton\n"
         "ManifestVersion: 1.6.0\n"}
    };

    const auto result = collect_winget(input);
    assert(result.records.size() == 2);
    assert(result.issues.empty());
    bool saw_x64 = false;
    bool saw_arm64 = false;
    bool saw_first = false;
    bool saw_second = false;
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        const auto& metadata = package.at("metadata");
        assert(metadata.at("packageIdentifier") == "Acme.Editor");
        assert(metadata.at("versionManifest") == path);
        assert(metadata.at("installerManifest") == path);
        assert(metadata.at("installerFileStatus") == "present");
        assert(metadata.at("installerDeclarationsStatus") == "present");
        assert(metadata.at("defaultLocale") == "en-US");
        assert(metadata.at("installers").size() == 2);
        const auto& locales = metadata.at("localeManifests");
        assert(locales.size() == 1);
        assert(locales.at(0).at("path") == path);
        assert(locales.at(0).at("locale") == "en-US");
        assert(locales.at(0).at("document").at("PackageName") == "Acme Editor");
        const auto index = metadata.at("selectedInstallerIndex").get<std::size_t>();
        const auto& effective = metadata.at("platformVariants").at(index).at("installer");
        assert(effective.at("InstallerType") == "portable");
        assert(effective.at("Scope") == "user");
        const auto& deps = package.at("dependencies");
        assert(deps.size() == 1);
        assert(deps.at(0).at("role") == "runtime");
        if (index == 0) saw_first = true;
        if (index == 1) saw_second = true;
        if (effective.at("Architecture") == "x64") {
            assert(deps.at(0).at("name") == "Acme.RuntimeX64");
            assert(deps.at(0).at("version") == ">=2.0");
            saw_x64 = true;
        } else {
            assert(effective.at("Architecture") == "arm64");
            assert(deps.at(0).at("name") == "Acme.RuntimeArm64");
            assert(deps.at(0).at("version") == ">=3.0");
            saw_arm64 = true;
        }
    }
    assert(saw_x64 && saw_arm64 && saw_first && saw_second);
}

} // namespace cx::upstream_native::tests

int main() {
    cx::upstream_native::tests::catalog_collect_winget_fixture();
    cx::upstream_native::tests::catalog_collect_winget_singleton_fixture();
}
