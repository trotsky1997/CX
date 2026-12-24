// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_collect_adapters.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include "../src/catalog_shard_reader.hpp"
#include "../src/catalog_local_publication.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
CollectionResult collect(const char* adapter, std::map<string, string> documents, Json options = Json::object()) {
    const auto provider = catalog_adapter_provider(adapter);
    CollectionInput input{"explicit-registry", "explicit-snapshot", std::move(documents)};
    auto result = collect_catalog_adapter(adapter, input, options);
    for (const auto& row : result.records) {
        assert(row.at("identity").at("provider") == provider && row.at("identity").at("registry") == input.registry);
        assert(row.at("capability") == "metadata-only" && row.at("observed").at("resolverAuthorized") == false);
    }
    return result;
}
}
int main() {
    const auto versions = collect("vcpkg-version-history", {
        {"versions/baseline.json", R"({"default":{"alpha":{"baseline":"1","port-version":1}}})"},
        {"versions/a-/alpha.json", R"({"versions":[{"version":"1","port-version":0,"git-tree":"opaque-zero"},{"version":"1","port-version":1,"git-tree":"opaque-one"}]})"}});
    assert(versions.records.size() == 2 && versions.records[0].at("id") != versions.records[1].at("id"));
    const auto modules = collect("bcr-source-versions", {
        {"modules/alpha/metadata.json", R"({"versions":["1","2"],"yanked_versions":{"2":"explicit withdrawal"}})"},
        {"modules/alpha/1/source.json", R"({"url":"file:///explicit/alpha.tar","platforms":["linux"]})"},
        {"modules/alpha/1/MODULE.bazel", "bazel_dep(name = \"beta\", version = \"3\")\n"}});
    assert(modules.records.size() == 2 && !modules.issues.empty());
    assert(modules.records[0].at("package").at("dependencies")[0].at("name") == "beta");
    assert(modules.records[1].at("package").at("metadata").at("missing_material_reason").is_string());
    assert(modules.records[1].at("identity").at("variant").at("yanked") == true);
    const auto repodata = collect("conda-removed-versions", {{"linux-64/repodata.json", R"({"info":{"subdir":"linux-64"},"packages":{"alpha-1-b0.tar.bz2":{"name":"alpha","version":"1","build":"b0","build_number":0,"depends":["beta >=2"]}},"packages.conda":{},"removed":["alpha-0-b0.tar.bz2"]})"}});
    assert(repodata.records.size() == 1 && repodata.coverage.at("removedEvidence").size() == 1);
    assert(repodata.coverage.at("withdrawalsInferred") == false);
    assert(repodata.records[0].at("package").at("dependencies")[0].at("requirement") == ">=2");
    const auto formulas = collect("brew-formula-aliases", {{"formulae.json", R"([{"name":"alpha","full_name":"tap/core/alpha","versions":{"stable":"2"},"aliases":["alpha-compat"],"versioned_formulae":["alpha@1"],"dependencies":["beta"]},{"name":"alpha@1","full_name":"tap/core/alpha@1","versions":{"stable":"1"}}])"}});
    assert(formulas.records.size() == 2 && formulas.coverage.at("aliases").at("aliases").size() == 1);
    assert(formulas.records[0].at("identity").at("name") == "tap/core/alpha");
    assert(formulas.records[0].at("package").at("metadata").at("versioned_formulae") == Json::array({"alpha@1"}));
    const auto family = collect("winget-manifest-family", {{"family.json", R"({"version":{"PackageIdentifier":"Example.Tool","PackageVersion":"1"},"defaultLocale":{"PackageLocale":"en-US","PackageName":"Tool"},"installers":[{"Architecture":"x64","Scope":"user","InstallerType":"exe","Dependencies":{"PackageDependencies":[{"PackageIdentifier":"Example.Runtime","MinimumVersion":"2"}]}},{"Architecture":"arm64","Scope":"machine","InstallerType":"msi"}],"locales":[]})"}});
    assert(family.records.size() == 2 && family.records[0].at("id") != family.records[1].at("id"));
    const auto binaries = collect("conan-package-revisions", {{"revisions.json", R"({"reference":"alpha/1@local/stable#R","packages":[{"package_id":"A","package_revision":"P","settings":{"compiler.libcxx":"libstdc++"}},{"package_id":"B","package_revision":"Q","settings":{"compiler.libcxx":"libstdc++11"}}]})"}});
    assert(binaries.records.size() == 2 && binaries.records[0].at("identity").at("variant") != binaries.records[1].at("identity").at("variant"));
    const auto scoop = collect("scoop-arch-manifest", {{"bucket/alpha.json", R"({"version":"1","url":"local-declared.zip","architecture":{"64bit":{"url":"local-x64.zip"},"arm64":{"url":"local-arm64.zip"}},"depends":["beta"]})"}});
    assert(scoop.records.size() == 3);
    const auto nuspecs = collect("chocolatey-nuspec-metadata", {
        {"one.nuspec", "<package><metadata><id>Example.Tool</id><version>1</version><dependencies><group targetFramework=\"net8.0\"><dependency id=\"Runtime\" version=\"[1,2)\"/></group><group targetFramework=\"net9.0\"/></dependencies></metadata></package>"},
        {"two.nuspec", "<package><metadata><id>Example.Tool</id><version>2</version></metadata></package>"}});
    assert(nuspecs.records.size() == 2 && nuspecs.records[0].at("id") != nuspecs.records[1].at("id"));
    assert(nuspecs.records[0].at("package").at("metadata").at("dependency_groups").size() == 2);
    assert(nuspecs.records[0].at("package").at("dependencies")[0].at("target_framework") == "net8.0");
    // Alias selection is explicit and uses the same normal query flow after
    // local publication. Versioned formula names are separate packages.
    Temp arena; const auto view = arena.dir / "brew.json", root = arena.dir / "publication";
    write(view, Json{{"format", "cx-catalog-view/1"}, {"manifest", {{"aliases", formulas.coverage.at("aliases")}}},
        {"records", formulas.records}, {"coverage", formulas.coverage}}.dump());
    const auto published = publish_catalog_local({view}, root, "formulas");
    assert(published.at("written") == true);
    const auto selected = select_catalog_publication(root);
    const auto alias = dispatch_catalog_flow("alias-query", {{"catalogs", Json::array({u8(root)})},
        {"source", u8(selected.path / "catalog.json")}, {"name", "alpha-compat"}, {"scope", "explicit-registry"}});
    assert(alias.at("ok") == true && alias.at("originalRecords")[0].at("identity").at("name") == "tap/core/alpha");
}
