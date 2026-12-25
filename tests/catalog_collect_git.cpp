// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

namespace cx::upstream_native::tests {

void catalog_collect_git_explicit_index_and_history() {
    CollectionInput input;
    input.registry = "example";
    input.snapshot = "snapshot-opaque";
    input.documents["index.json"] = R"({
      "packages": {
        "alpha": {
          "versions": {
            "1.0": {"commit":"main~1", "dependencies":{"zlib":">=1"}, "yanked":true},
            "2.0": {"revision":"refs/heads/stable", "platforms":["linux-x64","windows-x64"]}
          }
        }
      }
    })";

    const CollectionResult result = collect_git(input);
    assert(result.records.is_array());
    assert(result.records.size() == 3);
    assert(result.coverage.is_object());
    assert(result.issues.is_array());
}

void catalog_collect_git_per_package_releases_list() {
    CollectionInput input;
    input.registry = "example";
    input.snapshot = "snapshot-opaque";
    input.documents["packages/beta.json"] = R"({
      "name":"beta",
      "releases":[
        {"version":"1.2.0", "ref":"feature/opaque", "dependencies":["fmt"]},
        {"version":"1.3.0", "commit":"deadbeef", "variants":{"linux":{"triplet":"x64-linux"}}}
      ]
    })";

    const CollectionResult result = collect_git(input);
    assert(result.records.is_array());
    assert(result.records.size() == 2);
    assert(result.issues.is_array());
}

void catalog_collect_git_invalid_release_coverage() {
    CollectionInput input;
    input.registry = "example";
    input.snapshot = "release-coverage";
    input.documents["index.json"] = R"({
      "packages":{
        "alpha":{
          "version":"3","commit":"current-ref",
          "releases":{"1":{"commit":"old-ref"},"2":true,"3":null,"":{"commit":"missing-version"}}
        },
        "beta":{
          "releases":[{"version":"1","dependencies":["fmt"]},{"tag":"v2","ref":"stable"},
                      8,{},{"version":"","tag":""}]
        }
      }
    })";
    const auto result = collect_git(input);
    assert(result.records.size() == 4 && result.issues.size() == 6);
    assert(result.coverage["completeForInput"] == false);
    std::set<string> coordinates;
    for (const auto& row:result.records) {
        assert(row["capability"] == "metadata-only" && row["observed"]["resolverAuthorized"] == false);
        const auto& pkg = row["package"];
        const string name = pkg["name"].get<string>(), version = pkg["version"].get<string>();
        coordinates.insert(name + "@" + version);
        if (name == "alpha" && version == "3") assert(pkg["revision"]["commit"] == "current-ref");
        if (name == "alpha" && version == "1") assert(pkg["revision"]["commit"] == "old-ref");
        if (name == "beta" && version == "1") assert(pkg["dependencies"][0]["name"] == "fmt");
        if (name == "beta" && version == "v2") assert(pkg["revision"]["ref"] == "stable");
    }
    assert(coordinates == (std::set<string>{"alpha@1","alpha@3","beta@1","beta@v2"}));
    for (const auto& issue:result.issues) {
        assert(issue["code"] == "invalid-release");
        assert(issue["source"] == "index.json");
    }
}

} // namespace cx::upstream_native::tests

int main() {
    cx::upstream_native::tests::catalog_collect_git_explicit_index_and_history();
    cx::upstream_native::tests::catalog_collect_git_per_package_releases_list();
    cx::upstream_native::tests::catalog_collect_git_invalid_release_coverage();
}
