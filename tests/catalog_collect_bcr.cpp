// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

namespace cx::upstream_native {

void test_collect_bcr_multiple_versions() {
    CollectionInput input;
    input.registry = "bcr";
    input.snapshot = "fixture";
    input.documents = {
        {"modules/demo/metadata.json", R"({"versions":["1.0.0","2.0.0"],"yanked_versions":["1.0.0"]})"},
        {"modules/demo/1.0.0/source.json", R"({"url":"https://example.invalid/demo-1.0.0.tar.gz","integrity":"sha256-old","strip_prefix":"demo-1.0.0","patches":{"fix.patch":"opaque-integrity"},"patch_strip":1,"extra":{"flag":true}})"},
        {"modules/demo/1.0.0/patches/fix.patch", "patch fixture\n"},
        {"modules/demo/1.0.0/MODULE.bazel", "module(name = \"demo\", version = \"1.0.0\")\nbazel_dep(name = \"rules_cc\", version = \"0.0.9\")\n"},
        {"modules/demo/2.0.0/source.json", R"({"url":"https://example.invalid/demo-2.0.0.tar.gz","integrity":"sha256-new","strip_prefix":"demo-2.0.0","patches":["missing.patch"],"patch_strip":0})"},
        {"modules/demo/2.0.0/MODULE.bazel", "module(name = \"demo\", version = \"2.0.0\")\nbazel_dep(name = \"rules_cc\", version = \"0.1.0\")\nbazel_dep(name = \"platforms\")\n"}
    };
    const CollectionResult result = collect_bcr(input);
    assert(result.records.size() == 2);
    assert(result.issues.size() == 1);
    assert(result.issues.at(0).at("code") == "missing_local_file");
    assert(result.issues.at(0).at("source") == "modules/demo/2.0.0/patches/missing.patch");
    assert(result.coverage.at("completeForInput") == false);
    bool saw_old = false;
    bool saw_new = false;
    for (const auto& record : result.records) {
        const Json& identity = record.at("identity");
        const Json& package = record.at("package");
        const Json& variant = package.at("variant");
        const Json& metadata = package.at("metadata");
        const Json& deps = package.at("dependencies");
        if (identity.at("version") == "1.0.0") {
            saw_old = true;
            assert(variant.at("yanked") == true);
            assert(!variant.contains("yankedReason"));
            assert(metadata.at("source").at("url") == "https://example.invalid/demo-1.0.0.tar.gz");
            assert(metadata.at("source").at("extra").at("flag") == true);
            assert(metadata.at("patch_strip") == 1);
            const Json& patch = metadata.at("patches").at(0);
            assert(patch.at("supplied") == true);
            assert(patch.at("content") == "patch fixture\n");
            assert(record.at("observed").at("sourcePath") == "modules/demo/1.0.0/source.json");
            assert(deps.size() == 1);
            assert(deps.at(0).at("requirement") == "0.0.9");
        } else if (identity.at("version") == "2.0.0") {
            saw_new = true;
            assert(variant.at("yanked") == false);
            assert(metadata.at("patch_strip") == 0);
            assert(metadata.at("patches").at(0).at("supplied") == false);
            assert(!metadata.at("patches").at(0).contains("content"));
            assert(deps.size() == 2);
            assert(deps.at(1).at("name") == "platforms");
        }
    }
    assert(saw_old && saw_new);
}

void test_collect_bcr_yanked_reason_and_missing_version() {
    CollectionInput input;
    input.registry = "bcr";
    input.snapshot = "fixture";
    input.documents = {
        {"modules/demo/metadata.json", R"({"versions":{"1.0.0":{"note":"retained"},"2.0.0":{}},"yanked_versions":{"1.0.0":"Broken release"}})"},
        {"modules/demo/1.0.0/source.json", R"({"url":"https://example.invalid/archive","patches":{"../outside.patch":"opaque"}})"},
        {"modules/demo/1.0.0/MODULE.bazel", "module(name = \"demo\", version = \"1.0.0\")\n"},
        {"modules/demo/1.0.0/outside.patch", "must not be read as a patch"}
    };
    const CollectionResult result = collect_bcr(input);
    assert(result.records.size() == 1);
    assert(result.issues.size() == 2);
    assert(result.issues.at(0).at("code") == "invalid_local_path");
    assert(result.issues.at(1).at("code") == "missing_source");
    const Json& package = result.records.at(0).at("package");
    assert(package.at("variant").at("yanked") == true);
    assert(package.at("variant").at("yankedReason") == "Broken release");
    assert(package.at("metadata").at("version_metadata").at("note") == "retained");
    assert(package.at("metadata").at("patches").at(0).at("supplied") == false);
}

void test_collect_yanked_only_inventory() {
    CollectionInput input;
    input.registry = "bcr";
    input.snapshot = "yanked-only";
    input.documents = {
        {"modules/alpha/metadata.json", R"({"versions":["2"],"yanked_versions":{"1":"retired","2":"also retired","0":"missing material"}})"},
        {"modules/alpha/1/source.json", "{}"},
        {"modules/alpha/1/MODULE.bazel", "module(name=\"alpha\",version=\"1\")"},
        {"modules/alpha/2/source.json", "{}"},
        {"modules/alpha/2/MODULE.bazel", "module(name=\"alpha\",version=\"2\")"},
        {"modules/beta/metadata.json", R"({"versions":[],"yanked_versions":["1",{"version":"2","reason":"replaced"},42,{"reason":"invalid"}]})"},
        {"modules/beta/1/source.json", "{}"},
        {"modules/beta/1/MODULE.bazel", "module(name=\"beta\",version=\"1\")"},
        {"modules/beta/2/source.json", "{}"},
        {"modules/beta/2/MODULE.bazel", "module(name=\"beta\",version=\"2\")"},
        {"modules/gamma/metadata.json", R"({"versions":[],"yanked_versions":true})"}
    };
    const auto result = collect_bcr(input);
    assert(result.records.size() == 4 && result.issues.size() == 4);
    assert(result.coverage["completeForInput"] == false);
    std::set<string> observations;
    for (const auto& row : result.records) {
        const auto& package = row["package"];
        const string name = package["name"].get<string>();
        const string version = package["version"].get<string>();
        assert(observations.insert(name + "@" + version).second);
        assert(package["variant"]["yanked"] == true);
        if (name == "alpha") assert(package["variant"]["yankedReason"] == (version == "1" ? "retired" : "also retired"));
        else if (version == "2") assert(package["variant"]["yankedReason"] == "replaced");
        else assert(!package["variant"].contains("yankedReason"));
        assert(row["capability"] == "metadata-only" && row["observed"]["resolverAuthorized"] == false);
    }
    assert(observations == (std::set<string>{"alpha@1","alpha@2","beta@1","beta@2"}));
    unsigned missing=0, bad_entry=0, bad_collection=0;
    for (const auto& issue : result.issues) {
        if (issue["code"] == "missing_source") {
            ++missing;
            assert(issue["source"] == "modules/alpha/0/source.json");
        } else if (issue["code"] == "invalid_yanked_version") ++bad_entry;
        else if (issue["code"] == "invalid_yanked_versions") ++bad_collection;
    }
    assert(missing == 1 && bad_entry == 2 && bad_collection == 1);
}

} // namespace cx::upstream_native

int main() {
    cx::upstream_native::test_collect_bcr_multiple_versions();
    cx::upstream_native::test_collect_bcr_yanked_reason_and_missing_version();
    cx::upstream_native::test_collect_yanked_only_inventory();
    return 0;
}
