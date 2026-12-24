// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <map>
#include <set>
#include <string>

using namespace cx::upstream_native;
using cx::Json;
using cx::string;

namespace {

void test_static_and_remote() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "fixture";
    input.documents["recipes/zlib/config.yml"] =
        "versions:\n  \"1.2.13\":\n    folder: all\n  \"1.3.1\":\n    folder: 1.x\n";
    input.documents["recipes/zlib/conandata.yml"] =
        "sources:\n  \"1.2.13\":\n    url: https://example.invalid/zlib.tar.gz\n    sha256: fixture-value\n";
    input.documents["remote/inventory.json"] =
        R"({"recipes":[{"reference":"zlib/1.2.13@#rrev-1","revision":"rrev-1","requires":["zlib/1.2"],"packages":[{"id":"pkg-a","package_revision":"prev-2","settings":{"os":"Linux","arch":"x86_64"},"options":{"shared":false}}]}]})";

    const auto result = collect_conan(input);
    assert(result.records.is_array());
    assert(result.records.size() == 4);
    bool found_binary = false;
    bool found_folder = false;
    for (const auto& record : result.records) {
        const auto& identity = record.at("identity");
        const auto& variant = identity.at("variant");
        if (variant.is_object() && variant.value("kind", std::string()) == "binary") {
            found_binary = variant.value("package_id", std::string()) == "pkg-a" && variant.contains("settings");
            assert(identity.at("revision").at("package_revision") == "prev-2");
            assert(identity.at("revision").at("recipe_revision") == "rrev-1");
            assert(record.at("package").at("dependencies").size() == 1);
            assert(record.at("package").at("dependencies")[0].at("name") == "zlib");
        }
        if (variant.is_object() && variant.value("folder", std::string()) == "all") {
            found_folder = true;
            const auto& metadata = record.at("package").at("metadata");
            assert(metadata.at("legacy_flat_source") == true);
            assert(metadata.at("source_data_available") == true);
            assert(metadata.at("coverage").at("recipe_execution") == false);
        }
    }
    assert(found_binary && found_folder);
    assert(result.issues.empty());
}

// Compare coordinates across permutations without depending on input order.
std::set<std::string> collect_coordinates(const Json& recipes) {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "permutations";
    input.metadata_inputs.push_back({{"recipes", recipes}});
    const auto result = collect_conan(input);
    assert(result.issues.empty());
    assert(result.records.size() == 8);
    std::set<std::string> ids;
    std::set<std::string> revisions;
    std::set<std::string> binary_revisions;
    for (const auto& record : result.records) {
        assert(ids.insert(record.at("id").get<std::string>()).second);
        const auto& identity = record.at("identity");
        const auto& variant = identity.at("variant");
        if (variant.at("kind") == "recipe") {
            revisions.insert(identity.at("revision").get<std::string>());
        } else {
            const auto& revision = identity.at("revision");
            binary_revisions.insert(revision.at("recipe_revision").get<std::string>() + "/" +
                revision.at("package_id").get<std::string>() + "/" +
                revision.at("package_revision").get<std::string>());
        }
    }
    assert(revisions.size() == 2);
    assert(revisions.count("Rev:One#Opaque") == 1);
    assert(revisions.count("rev-Two") == 1);
    assert(binary_revisions.size() == 6);
    return ids;
}

void test_revision_permutations() {
    Json recipes = Json::parse(R"([
      {"reference":"lib/1.0@user/channel", "revision":"Rev:One#Opaque",
       "packages":[{"id":"same", "revision":"p:1#x"},
                   {"id":"same", "revision":"p2"},
                   {"id":"other", "revision":"p2"}]},
      {"reference":"lib/1.0@user/channel", "revision":"rev-Two",
       "packages":[{"id":"same", "revision":"p:1#x"},
                   {"id":"same", "revision":"p2"},
                   {"id":"other", "revision":"p2"}]}
    ])");
    const auto expected = collect_coordinates(recipes);
    for (auto& recipe : recipes) {
        Json reversed = Json::array();
        for (std::size_t i = recipe["packages"].size(); i > 0; --i)
            reversed.push_back(recipe["packages"][i - 1]);
        recipe["packages"] = reversed;
    }
    Json reversed = Json::array();
    for (std::size_t i = recipes.size(); i > 0; --i) reversed.push_back(recipes[i - 1]);
    assert(collect_coordinates(reversed) == expected);
}

void test_roles_and_binary_overrides() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "roles";
    input.documents["inventory.json"] = R"({"results":[{
      "reference":"lib/2.0#embedded", "revision":"explicit",
      "requires":["runtime/[>=1 <3]"],
      "build_requires":["builder/2"],
      "tool_requires":["compiler/3"],
      "test_requires":["testlib/4"],
      "packages":[
        {"package_id":"inherit", "package_revision":"P"},
        {"package_id":"override", "revision":"Q",
         "requires":["replacement/5"], "build_requires":[],
         "test_requires":["newtest/6"]},
        {"package_id":"clear", "requires":[], "tool_requires":[]}
      ]
    }]})";
    const auto result = collect_conan(input);
    assert(result.issues.empty());
    assert(result.records.size() == 4);
    for (const auto& record : result.records) {
        const auto& identity = record.at("identity");
        const auto& variant = identity.at("variant");
        const auto& deps = record.at("package").at("dependencies");
        std::map<std::string, std::string> by_role;
        for (const auto& dep : deps)
            by_role[dep.at("role").get<std::string>()] = dep.at("name").get<std::string>();
        if (variant.at("kind") == "recipe") {
            assert(identity.at("revision") == "explicit");
            assert(by_role.size() == 4);
        } else {
            assert(identity.at("revision").at("recipe_revision") == "explicit");
            const auto id = variant.at("package_id").get<std::string>();
            if (id == "inherit") {
                assert(by_role.size() == 4);
                assert(by_role.at("requires") == "runtime");
                assert(by_role.at("build_requires") == "builder");
                assert(by_role.at("tool_requires") == "compiler");
                assert(by_role.at("test_requires") == "testlib");
                assert(deps[0].at("requirement") == "[>=1 <3]");
            } else if (id == "override") {
                assert(by_role.size() == 3);
                assert(by_role.at("requires") == "replacement");
                assert(by_role.count("build_requires") == 0);
                assert(by_role.at("tool_requires") == "compiler");
                assert(by_role.at("test_requires") == "newtest");
            } else {
                assert(id == "clear");
                assert(by_role.size() == 2);
                assert(by_role.at("build_requires") == "builder");
                assert(by_role.at("test_requires") == "testlib");
                assert(by_role.count("requires") == 0);
                assert(by_role.count("tool_requires") == 0);
            }
        }
    }
}

void test_embedded_and_separate_revision() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "references";
    input.metadata_inputs.push_back(Json::parse(R"({"recipes":[
      {"ref":"lib/1#R1", "packages":[{"id":"p", "revision":"v"}]},
      {"reference":"lib/1", "recipe_revision":"R2", "packages":[{"id":"p", "revision":"v"}]},
      {"reference":"lib/1", "revision":"R1", "packages":[{"id":"p", "revision":"v"}]}
    ]})"));
    const auto result = collect_conan(input);
    assert(result.records.size() == 4);
    std::size_t duplicates = 0;
    for (const auto& issue : result.issues) {
        assert(issue.at("code") == "duplicate-identity");
        ++duplicates;
    }
    assert(duplicates == 2);
}

void test_static_folder_selection() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "static";
    input.documents["root/recipes/example/config.yaml"] =
        "versions:\n  \"1.0\":\n    folder: old\n  \"2.0\":\n    folder: new\n";
    input.documents["root/recipes/example/old/conandata.yaml"] =
        "sources:\n  \"1.0\":\n    url: https://example.invalid/old\n";
    input.documents["root/recipes/example/old/conandata.yml"] =
        "sources:\n  \"1.0\":\n    url: https://example.invalid/preferred\n";
    input.documents["root/recipes/example/new/conandata.yml"] =
        "sources:\n  \"2.0\":\n    sha256: opaque-checksum\n";
    input.documents["root/recipes/example/old/conanfile.py"] = "raise RuntimeError('never execute')";
    const auto result = collect_conan(input);
    assert(result.issues.empty());
    assert(result.records.size() == 2);
    for (const auto& record : result.records) {
        const auto& identity = record.at("identity");
        const auto version = identity.at("version").get<std::string>();
        const auto& metadata = record.at("package").at("metadata");
        assert(identity.at("revision").is_null());
        assert(metadata.at("recipe_folder_available") == true);
        assert(metadata.at("source_data_available") == true);
        assert(!metadata.contains("legacy_flat_source"));
        if (version == "1.0") {
            assert(metadata.at("folder") == "old");
            assert(metadata.at("sources").at(version).at("url") == "https://example.invalid/preferred");
        } else {
            assert(version == "2.0");
            assert(metadata.at("folder") == "new");
        }
    }
}

} // namespace

int main() {
    test_static_and_remote();
    test_revision_permutations();
    test_roles_and_binary_overrides();
    test_embedded_and_separate_revision();
    test_static_folder_selection();
    return 0;
}
