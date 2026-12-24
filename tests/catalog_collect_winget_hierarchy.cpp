// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

using namespace cx::upstream_native;

int main() {
    CollectionInput input;
    input.registry = "winget";
    input.snapshot = "hierarchy-fixture";
    input.documents = {
        {"manifests/a/Acme/Tools/Editor/1.2.0/Acme.Tools.Editor.yaml",
         "PackageIdentifier: Acme.Tools.Editor\n"
         "PackageVersion: 1.2.0\n"
         "DefaultLocale: en-US\n"
         "ManifestType: version\n"
         "ManifestVersion: 1.6.0\n"},
        {"manifests/a/Acme/Tools/Editor/1.2.0/Acme.Tools.Editor.installer.yaml",
         "PackageIdentifier: Acme.Tools.Editor\n"
         "PackageVersion: 1.2.0\n"
         "InstallerType: portable\n"
         "Installers:\n"
         "  - Architecture: x64\n"
         "    InstallerUrl: https://example.invalid/editor-x64.zip\n"
         "    Dependencies:\n"
         "      PackageDependencies:\n"
         "        - PackageIdentifier: Acme.Runtime.X64\n"
         "          MinimumVersion: 2.0\n"
         "  - Architecture: arm64\n"
         "    InstallerUrl: https://example.invalid/editor-arm64.zip\n"
         "    Dependencies:\n"
         "      PackageDependencies:\n"
         "        - PackageIdentifier: Acme.Runtime.Arm\n"
         "          MinimumVersion: 3.0\n"
         "ManifestType: installer\n"},
        {"manifests/a/Acme/Tools/Editor/1.2.0/Acme.Tools.Editor.locale.en-US.yaml",
         "PackageIdentifier: Acme.Tools.Editor\n"
         "PackageVersion: 1.2.0\n"
         "PackageLocale: en-US\n"
         "PackageName: Acme Editor\n"
         "ShortDescription: A source fixture\n"
         "ManifestType: locale\n"},
        {"manifests/a/acme.legacy/4.0/acme.legacy.yaml",
         R"({"PackageIdentifier":"Acme.Legacy","PackageVersion":"4.0","PackageName":"Legacy"})"},
        {"manifests/a/acme.legacy/4.0/acme.legacy.installer.yaml",
         R"({"PackageIdentifier":"Acme.Legacy","PackageVersion":"4.0","Installers":[]})"},
        {"manifests/a/Acme/Broken/1.0/Acme.Broken.yaml",
         "PackageIdentifier: Acme.Other\nPackageVersion: 1.0\n"},
        {"manifests/a/Acme/Broken/1.0/Acme.Broken.installer.yaml",
         "PackageIdentifier: Acme.Other\nPackageVersion: 1.0\nInstallers: []\n"},
        {"manifests/a/Acme/Mismatch/2.0/Acme.Mismatch.yaml",
         "PackageIdentifier: Acme.Mismatch\nPackageVersion: 2.0\n"},
        {"manifests/a/Acme/Mismatch/2.0/Acme.Mismatch.installer.yaml",
         "PackageIdentifier: Acme.Mismatch\nPackageVersion: 3.0\nInstallers: []\n"},
        {"manifests/a/Acme/Malformed/1.0/Acme.Malformed.yaml",
         "PackageIdentifier: [unterminated\n"},
        {"manifests/a/Acme/Missing/1.0/Acme.Missing.installer.yaml",
         "PackageIdentifier: Acme.Missing\nPackageVersion: 1.0\nInstallers: []\n"}
    };

    const auto result = collect_winget(input);
    bool saw_legacy = false;
    bool saw_x64 = false;
    bool saw_arm = false;
    std::size_t editor_records = 0;
    for (const auto& record : result.records) {
        const auto& metadata = record.at("package").at("metadata");
        const auto id = metadata.at("packageIdentifier").get<std::string>();
        if (id == "Acme.Legacy") {
            saw_legacy = metadata.at("packageVersion") == "4.0";
        } else {
            assert(id == "Acme.Tools.Editor");
            ++editor_records;
            assert(metadata.at("packageVersion") == "1.2.0");
            assert(metadata.at("installers").size() == 2);
            assert(metadata.at("localeManifests").size() == 1);
            assert(metadata.at("localeManifests").at(0).at("locale") == "en-US");
            const auto& deps = record.at("package").at("dependencies");
            assert(deps.size() == 1);
            const auto& dep = deps.at(0);
            assert(dep.at("role") == "runtime");
            if (dep.at("name") == "Acme.Runtime.X64") {
                assert(dep.at("version") == ">=2.0");
                saw_x64 = true;
            } else {
                assert(dep.at("name") == "Acme.Runtime.Arm");
                assert(dep.at("version") == ">=3.0");
                saw_arm = true;
            }
        }
    }
    assert(saw_legacy);
    assert(editor_records == 2 && saw_x64 && saw_arm);
    assert(!result.issues.empty());
    return 0;
}
