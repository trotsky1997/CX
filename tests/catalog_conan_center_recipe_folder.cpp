// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <map>
#include <string>

using namespace cx::upstream_native;
using cx::Json;

int main() {
    CollectionInput input;
    input.registry = "conan";
    input.snapshot = "recipe-folder-fixture";
    input.documents = {
        {"recipes/example/config.yml",
         "versions:\n"
         "  '1.0':\n    folder: all\n"
         "  '1.1':\n    folder: all\n"
         "  '2.0':\n    folder: v2\n"
         "  '3.0':\n    folder: absent\n"
         "  '4.0':\n    folder: incomplete\n"
         "  '5.0':\n    folder: empty\n"},
        {"recipes/example/all/conanfile.py", "raise RuntimeError('must never execute')\n"},
        {"recipes/example/all/conandata.yml",
         "sources:\n"
         "  '1.0':\n"
         "    url: https://example.invalid/one.tar.gz\n"
         "    sha256: '001abc'\n"
         "  '1.1':\n"
         "    url: [https://example.invalid/one-one.tar.gz, https://mirror.invalid/one-one.tar.gz]\n"
         "    sha256: '002abc'\n"},
        {"recipes/example/v2/conandata.yaml",
         "sources:\n"
         "  '2.0':\n    url: https://example.invalid/two.tar.gz\n    sha256: '003abc'\n"
         "  '1.0':\n    url: https://example.invalid/wrong-folder.tar.gz\n"},
        {"recipes/example/incomplete/conanfile.py", "raise RuntimeError('never')\n"},
        {"recipes/example/empty/conandata.yml", "sources:\n  '5.0': {}\n"},
        {"recipes/legacy/config.yaml", "versions:\n  '0.9':\n    folder: all\n"},
        {"recipes/legacy/conandata.yaml",
         "sources:\n  '0.9':\n    url: https://example.invalid/legacy.zip\n    sha256: abc\n"},
        {"recipes/missing/config.yml", "versions:\n  '1.0':\n    folder: all\n"},
        {"recipes/orphan/all/conanfile.py", "raise RuntimeError('never')\n"},
        {"recipes/nosource/config.yml", "versions:\n  '1.0':\n    folder: all\n"},
        {"recipes/nosource/all/conandata.yml", "sources:\n  '0.9': {}\n"}
    };
    const auto result = collect_conan(input);
    std::map<std::string, Json> metadata;
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        const auto& data = package.at("metadata");
        const auto folder = data.at("folder").get<std::string>();
        const auto& sources = data.at("sources");
        if (folder == "all" && data.contains("legacy_flat_source")) {
            assert(sources.at("0.9").at("url") == "https://example.invalid/legacy.zip");
            assert(data.at("source_data_available") == true);
        }
        if (folder == "v2") assert(sources.at("2.0").at("url") == "https://example.invalid/two.tar.gz");
        if (folder == "all" && sources.contains("1.0")) {
            assert(sources.at("1.0").at("url") == "https://example.invalid/one.tar.gz");
            metadata["one"] = data;
        }
        if (folder == "all" && sources.contains("1.1")) {
            assert(sources.at("1.1").at("url").is_array());
            assert(sources.at("1.1").at("url").size() == 2);
            metadata["one_one"] = data;
        }
        if (folder == "absent") {
            assert(data.at("recipe_folder_available") == false);
            assert(data.at("source_data_available") == false);
            assert(sources.empty());
            metadata["absent"] = data;
        }
        if (folder == "incomplete") {
            assert(data.at("recipe_folder_available") == true);
            assert(data.at("source_data_available") == false);
            metadata["incomplete"] = data;
        }
        if (folder == "empty") {
            assert(data.at("source_data_available") == true);
            assert(sources.at("5.0").is_object() && sources.at("5.0").empty());
            metadata["empty"] = data;
        }
    }
    assert(result.records.size() == 9);
    assert(metadata.size() == 5);
    bool saw_legacy = false;
    bool saw_missing_version = false;
    for (const auto& record : result.records) {
        const auto& data = record.at("package").at("metadata");
        if (data.contains("legacy_flat_source")) saw_legacy = true;
        if (data.at("recipe_folder_available") == true &&
            data.at("source_data_available") == false && data.at("folder") == "all")
            saw_missing_version = true;
    }
    assert(saw_legacy && saw_missing_version);
    assert(!result.issues.empty());

    CollectionInput no_recipe;
    no_recipe.registry = "conan";
    no_recipe.snapshot = "no-recipe";
    no_recipe.documents = {{"recipes/orphan/all/conandata.yml", "sources:\n  '1.0': {}\n"}};
    const auto missing = collect_conan(no_recipe);
    assert(missing.records.empty());
    assert(!missing.issues.empty());
    return 0;
}
