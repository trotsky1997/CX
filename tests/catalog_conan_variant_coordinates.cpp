// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_variant_coordinates.hpp"

#include <cassert>

using namespace cx::upstream_native;

// Source-only test entry point for the parent test runner.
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
