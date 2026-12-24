// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_vcpkg_version_history.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
int main() {
    CollectionInput input{"local-vcpkg", "explicit-source", {}};
    input.documents["versions/baseline.json"] = R"({"default":{"alpha":{"baseline":"1.0","port-version":1},"missing":{"baseline":"2"}}})";
    input.documents["versions/a-/alpha.json"] = R"({"versions":[{"version-string":"1.0","port-version":0,"git-tree":"opaque-tree-0"},{"version-string":"1.0","port-version":1,"git-tree":"opaque-tree-1"},{"version-date":"2026-12-01","port-version":0,"git-tree":"opaque-tree-date"}]})";
    const auto result = collect_vcpkg_version_history(input);
    assert(result.records.size() == 3 && !result.issues.empty());
    assert(result.records[0].at("identity").at("provider") == "vcpkg");
    assert(result.records[0].at("identity").at("registry") == "local-vcpkg");
    assert(result.records[0].at("id") != result.records[1].at("id"));
    assert(result.records[0].at("identity").at("version") == "1.0" && result.records[1].at("identity").at("version") == "1.0");
    assert(result.records[0].at("package").at("metadata").at("baseline-selected") == false);
    assert(result.records[1].at("package").at("metadata").at("baseline-selected") == true);
    assert(result.records[2].at("identity").at("variant").at("version-scheme") == "version-date");
    assert(result.records[2].at("capability") == "metadata-only" && !result.records[2].contains("recordSha256"));
    CollectionInput relative{"same-registry", "relative-versions-root", {}};
    relative.documents["baseline.json"] = R"({"default":{"alpha":{"baseline":"1","port-version":0}}})";
    relative.documents["a-/alpha.json"] = R"({"versions":[{"version":"1","git-tree":"opaque-tree"}]})";
    assert(collect_vcpkg_version_history(relative).records.size() == 1);
    relative.documents["a-/alpha.json"] = R"({"versions":[{"version":"1","port-version":-1,"git-tree":"opaque-tree"}]})";
    const auto invalid = collect_vcpkg_version_history(relative);
    assert(invalid.records.empty() && !invalid.issues.empty());
}
