// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <set>
#include <string>

using namespace cx::upstream_native;
using cx::string;

namespace {

CollectionInput make_input() {
    CollectionInput input;
    input.registry = "example";
    input.snapshot = "snapshot-opaque";
    return input;
}

std::size_t count_records(const CollectionResult& result, const string& name,
                          const string& source) {
    std::size_t count = 0;
    for (const auto& record : result.records) {
        if (record.at("identity").at("name") == name &&
            record.at("observed").at("sourcePath") == source)
            ++count;
    }
    return count;
}

bool has_issue(const CollectionResult& result, const string& source) {
    for (const auto& issue : result.issues) {
        if (issue.at("source") == source) return true;
    }
    return false;
}

void explicit_index_and_history() {
    auto input = make_input();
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
    const auto result = collect_git(input);
    assert(result.records.is_array());
    assert(result.records.size() == 3);
    assert(result.coverage.is_object());
    assert(result.issues.is_array());
}

void standalone_package()
{
    auto input = make_input();
    input.documents["packages/beta.json"] = R"({
      "name":"beta",
      "releases":[
        {"version":"1.2.0", "ref":"feature/opaque", "dependencies":["fmt"]},
        {"version":"1.3.0", "commit":"deadbeef", "variants":{"linux":{"triplet":"x64-linux"}}}
      ]
    })";
    const auto result = collect_git(input);
    assert(result.records.is_array());
    assert(result.records.size() == 2);
    assert(result.issues.is_array());
    assert(result.issues.empty());
    assert(count_records(result, "beta", "packages/beta.json") == 2);
}

void referenced_packages_and_provenance() {
    auto input = make_input();
    input.documents["index.json"] = R"({
      "packages": {
        "alpha":"packages/nested/alpha.json",
        "beta":{"document":"packages/beta.json"}
      }
    })";
    input.documents["packages/nested/alpha.json"] = R"({
      "releases":[{"version":"1.0", "commit":"abc123"}]
    })";
    input.documents["packages/beta.json"] = R"({
      "releases":[{"version":"2.0", "ref":"stable"}]
    })";
    input.documents["packages/unrelated.json"] = R"({
      "name":"unrelated", "releases":[{"version":"3.0", "commit":"def456"}]
    })";
    const auto result = collect_git(input);
    assert(result.issues.empty());
    assert(result.records.size() == 3);
    assert(result.coverage.at("completeForInput") == true);
    assert(count_records(result, "alpha", "packages/nested/alpha.json") == 1);
    assert(count_records(result, "beta", "packages/beta.json") == 1);
    assert(count_records(result, "unrelated", "packages/unrelated.json") == 1);
    for (const auto& record : result.records) {
        assert(record.at("observed").at("snapshot") == input.snapshot);
        assert(record.at("observed").at("metadataOnly") == true);
        assert(record.at("observed").at("resolverAuthorized") == false);
    }
}

void missing_and_escaping_references() {
    auto input = make_input();
    input.documents["index.json"] = R"({
      "packages": {
        "missing":"packages/missing.json",
        "escape":{"document":"../../outside.json"}
      }
    })";
    input.documents["../../outside.json"] = R"({
      "name":"outside", "releases":[{"version":"1.0", "commit":"abc"}]
    })";
    input.documents["packages/valid.json"] = R"({
      "name":"valid", "releases":[{"version":"1.0", "commit":"def"}]
    })";
    const auto result = collect_git(input);
    assert(!result.issues.empty());
    assert(result.coverage.at("completeForInput") == false);
    assert(has_issue(result, "packages/missing.json"));
    assert(has_issue(result, "../../outside.json"));
    assert(result.records.size() == 1);
    assert(count_records(result, "valid", "packages/valid.json") == 1);
}

void duplicate_references() {
    auto input = make_input();
    input.documents["index.json"] = R"({
      "packages": {
        "alpha":"packages/alpha.json",
        "alias":{"document":"packages/alpha.json"}
      }
    })";
    input.documents["packages/alpha.json"] = R"({
      "name":"alpha", "releases":[
        {"version":"1.0", "commit":"abc"},
        {"version":"2.0", "commit":"def"}
      ]
    })";
    input.documents["packages/other.json"] = R"({
      "name":"other", "releases":[{"version":"1.0", "commit":"ghi"}]
    })";
    const auto result = collect_git(input);
    assert(result.records.size() == 3);
    assert(count_records(result, "alpha", "packages/alpha.json") == 2);
    assert(count_records(result, "other", "packages/other.json") == 1);
    std::set<string> ids;
    for (const auto& record : result.records)
        assert(ids.insert(record.at("id").get<string>()).second);
}

void referenced_release_details() {
    auto input = make_input();
    input.documents["index.json"] = R"({
      "packages":{"gamma":{"document":"packages/deep/gamma.json"}}
    })";
    input.documents["packages/deep/gamma.json"] = R"({
      "name":"gamma-native",
      "releases":[
        {"version":"1.0", "ref":"release/1", "dependencies":{"zlib":">=1"}},
        {"version":"2.0", "commit":"abcdef", "variants":{"linux":{"triplet":"x64-linux"}}}
      ]
    })";
    const auto result = collect_git(input);
    assert(result.issues.empty());
    assert(count_records(result, "gamma-native", "packages/deep/gamma.json") == 2);
    bool dependency_found = false;
    bool variant_found = false;
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        if (record.at("identity").at("version") == "1.0") {
            const auto dependencies = package.at("dependencies").dump();
            dependency_found = dependencies.find("zlib") != string::npos &&
                               dependencies.find(">=1") != string::npos;
        }
        if (record.at("identity").at("version") == "2.0") {
            const auto variant = package.at("variant").dump();
            variant_found = variant.find("linux") != string::npos;
        }
    }
    assert(dependency_found);
    assert(variant_found);
}

void nested_index_and_variant_dependencies() {
    auto input = make_input();
    input.documents["tools/cx-index.json"] = R"({"packages":{"alpha":"../packages/alpha.json"}})";
    input.documents["packages/alpha.json"] = R"({
        "version":"1.0",
        "versions":{"1.0":{"variants":{
            "linux":{"dependencies":{"foo":{"version":"2","when":"shared"}}},
            "windows":{"dependencies":[{"name":"bar","requirement":"3","platform":"windows"}]}
        }}}
    })";
    const auto result = collect_git(input);
    assert(result.issues.empty() && result.records.size() == 2);
    assert(result.records[0]["id"] != result.records[1]["id"]);
    const auto& linux_dep = result.records[0]["package"]["dependencies"][0];
    assert(linux_dep["name"] == "foo" && linux_dep["requirement"] == "2" && linux_dep["when"] == "shared");
    const auto& windows_dep = result.records[1]["package"]["dependencies"][0];
    assert(windows_dep["name"] == "bar" && windows_dep["requirement"] == "3" && windows_dep["platform"] == "windows");
}

} // namespace

int main() {
    explicit_index_and_history();
    standalone_package();
    referenced_packages_and_provenance();
    missing_and_escaping_references();
    duplicate_references();
    referenced_release_details();
    nested_index_and_variant_dependencies();
    return 0;
}
