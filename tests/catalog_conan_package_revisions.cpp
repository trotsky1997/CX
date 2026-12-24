// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_package_revisions.hpp"

#include <cassert>

using namespace cx;
using namespace cx::upstream_native;

int main() {
    CollectionInput input;
    input.registry = "local-conan";
    input.snapshot = "fixture";
    input.documents["revisions.json"] = R"json({
      "reference": "Widget/1.0@Acme/stable#RecipeA",
      "metadata": {"license": "MIT", "description": "recipe description"},
      "requires": ["build-tool/3.0"],
      "packages": [
        {"package_id": "IDold", "package_revision": "PrevA",
         "settings": {"os": "Linux", "arch": "x86_64", "compiler.libcxx": "libstdc++"},
         "options": {"shared": false}, "requires": ["dep/2.0#R:ID#P"],
         "metadata": {"build_type": "binary metadata"}},
        {"package_id": "IDnew", "package_revision": "PrevB",
         "settings": {"os": "Linux", "arch": "x86_64", "compiler.libcxx": "libstdc++11"},
         "options": {"shared": true}, "requires": []}
      ]
    })json";
    const auto result = collect_conan_package_revisions(input);
    assert(result.records.is_array());
    assert(result.records.size() == 2);
    assert(result.issues.empty());
    const string first = result.records[0].dump();
    const string second = result.records[1].dump();
    assert(first.find("Widget/1.0@Acme/stable#RecipeA:IDold#PrevA") != string::npos);
    assert(second.find("Widget/1.0@Acme/stable#RecipeA:IDnew#PrevB") != string::npos);
    assert(result.records[0]["identity"]["variant"]["settings"]["compiler.libcxx"] == "libstdc++");
    assert(result.records[1]["identity"]["variant"]["settings"]["compiler.libcxx"] == "libstdc++11");
    assert(result.records[0]["identity"]["variant"]["options"]["shared"] == false);
    assert(result.records[1]["identity"]["variant"]["options"]["shared"] == true);
    assert(first.find("dep/2.0#R:ID#P") != string::npos);
    assert(first.find("recipe description") != string::npos);
    assert(first.find("binary metadata") != string::npos);

    CollectionInput malformed;
    malformed.registry = "local-conan";
    malformed.snapshot = "invalid";
    malformed.documents["bad.json"] = R"({"reference":"widget/1.0#R","packages":[{"package_id":"ID"}]})";
    const auto rejected = collect_conan_package_revisions(malformed);
    assert(rejected.records.empty());
    assert(!rejected.issues.empty());

    CollectionInput anonymous;
    anonymous.registry = "local-conan";
    anonymous.snapshot = "anonymous";
    anonymous.documents["local.json"] = R"({"reference":"widget/1.0#R","packages":[{"package_id":"ID","package_revision":"P"}]})";
    const auto imported = collect_conan_package_revisions(anonymous);
    assert(imported.records.size() == 1);
    assert(imported.issues.empty());
    assert(imported.records[0].dump().find("widget/1.0#R:ID#P") != string::npos);
}
