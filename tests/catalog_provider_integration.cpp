// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_collect.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
CollectionInput source(const char* registry) { CollectionInput result; result.registry = registry; result.snapshot = "explicit-local-fixture"; return result; }
}
int main() {
    auto brew = source("homebrew/core");
    brew.documents["formula.json"] = R"({"name":"demo","versions":{"stable":"2.1"},"dependencies":["base"],
      "bottle":{"stable":{"rebuild":3,"files":{"x86_64_linux":{}}}},
      "variations":{"arm64_sonoma":{"dependencies":["arm-only"]}}})";
    const auto formulas = collect_homebrew(brew);
    assert(formulas.records.size() == 2);
    bool arm = false, linux = false;
    for (const auto& record : formulas.records) {
        assert(record.at("identity").at("version") == "2.1" && record.at("capability") == "metadata-only");
        const auto& variant = record.at("identity").at("variant");
        const auto& deps = record.at("package").at("dependencies");
        if (variant.at("bottleTag") == "arm64_sonoma") { arm = true; assert(deps[0].at("name") == "arm-only"); }
        if (variant.at("bottleTag") == "x86_64_linux") { linux = true; assert(deps[0].at("name") == "base"); }
        assert(variant.at("bottleRebuild") == 3);
    }
    assert(arm && linux);

    auto winget = source("winget");
    winget.documents["manifests/a/Acme.App/1/Acme.App.installer.yaml"] = R"({"PackageIdentifier":"Acme.App","PackageVersion":"1", "InstallerType":"msi",
      "Scope":"machine","Platform":["Windows.Desktop"],"Installers":[
        {"Architecture":"x64","Dependencies":{"PackageDependencies":[{"PackageIdentifier":"Runtime.X64"}]}},
        {"Architecture":"arm64","Dependencies":{"PackageDependencies":[{"PackageIdentifier":"Runtime.ARM64"}]}}
      ]})";
    const auto installers = collect_winget(winget);
    assert(installers.records.size() == 2 && installers.records[0].at("id") != installers.records[1].at("id"));
    for (const auto& record : installers.records) {
        const auto& variant = record.at("identity").at("variant").at("platform");
        assert(variant.at("platform") == Json::array({"Windows.Desktop"}));
        assert(variant.at("scope") == "machine" && variant.at("installerType") == "msi");
        const auto& deps = record.at("package").at("dependencies");
        assert(deps.size() == 1);
        assert(deps[0].at("name") == (variant.at("architecture") == "x64" ? "Runtime.X64" : "Runtime.ARM64"));
    }

    auto vcpkg = source("vcpkg");
    vcpkg.documents["ports/demo/vcpkg.json"] = R"({"name":"demo","version-semver":"1.5.0","port-version":2})";
    const auto versions = collect_vcpkg(vcpkg);
    assert(versions.records.size() == 1);
    assert(versions.records[0].at("identity").at("revision").at("port-version") == 2);
    assert(versions.records[0].at("package").at("metadata").at("versionScheme") == "version-semver");
    vcpkg.documents["ports/demo/vcpkg.json"] = R"({"name":"demo","version-semver":"1.5.0","port-version":-1})";
    assert(collect_vcpkg(vcpkg).records.empty());

    auto bcr = source("bcr");
    bcr.documents["modules/demo/metadata.json"] = R"({"versions":["1"]})";
    bcr.documents["modules/demo/1/source.json"] = R"({"url":"https://example.invalid/declared-only"})";
    bcr.documents["modules/demo/1/MODULE.bazel"] = "module(name=\"demo\",version=\"1\")\nbazel_dep(\n name=\"rules_cc\",\n version=\"0.1\",\n)\n";
    const auto modules = collect_bcr(bcr);
    assert(modules.records.size() == 1 && modules.issues.empty());
    const auto& deps = modules.records[0].at("package").at("dependencies");
    assert(deps.size() == 1 && deps[0].at("name") == "rules_cc" && deps[0].at("requirement") == "0.1");
    assert(modules.records[0].at("package").at("metadata").at("moduleDependencyIssues").empty());
}
