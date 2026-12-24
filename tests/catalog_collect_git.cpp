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

} // namespace cx::upstream_native::tests

int main() {
    cx::upstream_native::tests::catalog_collect_git_explicit_index_and_history();
    cx::upstream_native::tests::catalog_collect_git_per_package_releases_list();
}
