// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_variant_coordinates.hpp"

#include <cassert>

using namespace cx::upstream_native;
using cx::string;

// Executable local collector regression.
void test_catalog_conan_variant_coordinates() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "fixture";
    input.documents["page-1.json"] = R"json({
      "recipes": [
        {"reference":"lib/1.0@team/stable#r1", "packages":[
          {"package_id":"id1", "package_revision":"p1",
           "settings":{"os":"Linux","arch":"x86_64","build_type":"Release"},
           "options":{"shared":true}, "requires":["dep/2.0#dr"]},
          {"package_id":"id2", "package_revision":"p2",
           "settings":{"os":"Windows","arch":"x86_64"},
           "options":{"shared":false}}
        ]},
        {"reference":"lib/1.0@team/stable#r2", "packages":[
          {"package_id":"id1", "package_revision":"p3",
           "settings":{"os":"Linux"},"options":{}}
        ]},
        {"reference":"lib/2.0#r4", "packages":[]}
      ]
    })json";
    input.documents["page-2.json"] = R"json({
      "reference":"lib/1.0@team/stable#r1",
      "packages":[{"package_id":"id1","package_revision":"p1",
        "settings":{"os":"Linux","arch":"x86_64","build_type":"Release"},
        "options":{"shared":true}}]
    })json";
    const auto result = collect_conan_variant_coordinates(input);
    // Three recipe revisions and three package revisions.
    assert(result.records.size() == 6);
    bool found_repeat = false;
    for (const auto& record : result.records) {
        const string serialized = record.dump();
        if (serialized.find("lib/1.0@team/stable#r1:id1#p1") != string::npos) {
            found_repeat = true;
            assert(serialized.find("page-1.json") != string::npos);
            assert(serialized.find("page-2.json") != string::npos);
            assert(serialized.find("Release") != string::npos);
            assert(serialized.find("shared") != string::npos);
            assert(serialized.find("history_complete\":false") != string::npos);
        }
    }
    assert(found_repeat);

    CollectionInput invalid;
    invalid.registry = "conan";
    invalid.snapshot = "malformed";
    invalid.documents["bad.json"] = R"json({"recipes":[
      {"reference":"lib/1.0"},
      {"reference":"lib/2.0#r1","packages":[
        {"package_id":"id"},
        {"package_id":"id","package_revision":"p1","settings":[]}
      ]}
    ]})json";
    const auto partial = collect_conan_variant_coordinates(invalid);
    assert(partial.records.size() == 1);
    assert(!partial.issues.empty());
}

int main() {
    test_catalog_conan_variant_coordinates();
    CollectionInput anonymous;
    anonymous.registry = "local-conan";
    anonymous.snapshot = "anonymous";
    anonymous.documents["one.json"] = R"json({"reference":"widget/1.0#r1","packages":[
      {"package_id":"p","package_revision":"a","settings":{"os":"Linux"},"options":{"shared":true}}
    ]})json";
    anonymous.documents["two.json"] = R"json({"recipes":[
      {"reference":"widget/1.0#r1","packages":[{"package_id":"p","package_revision":"a"}]},
      {"reference":"widget/1.0@team/stable#r1","packages":[{"package_id":"p","package_revision":"a"}]}
    ]})json";
    const auto actual=collect_conan_variant_coordinates(anonymous);
    assert(actual.records.size()==4 && actual.issues.empty());
    bool anon_recipe=false,anon_binary=false,scoped=false;
    for(const auto& row:actual.records) {
        assert(row["capability"]=="metadata-only");
        assert(row["observed"]["resolverAuthorized"]==false);
        const auto& id=row["identity"]["nativeId"];
        const auto& meta=row["package"]["metadata"];
        if(id=="widget/1.0#r1") {
            anon_recipe=true;
            assert(meta["user"]=="" && meta["channel"]=="");
            assert(meta["observations"].size()==2);
        } else if(id=="widget/1.0#r1:p#a") {
            anon_binary=true;
            assert(meta["user"]=="" && meta["channel"]=="");
            assert(meta["observations"].size()==2);
            assert(row["identity"]["variant"]["variants"]["settings"]["os"]=="Linux");
            assert(row["identity"]["variant"]["variants"]["options"]["shared"]==true);
        } else if(id=="widget/1.0@team/stable#r1:p#a") {
            scoped=true;
            assert(meta["user"]=="team" && meta["channel"]=="stable");
        }
    }
    assert(anon_recipe && anon_binary && scoped);
}
