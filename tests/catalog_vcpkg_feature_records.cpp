// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_vcpkg_feature_records.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::upstream_native;

namespace {

void test_manifest_features() {
    const Json manifest = Json::parse(R"json({
      "name":"sample", "version-semver":"1.2.3", "port-version":2,
      "default-features":["ssl", {"name":"tools", "platform":"windows"}],
      "dependencies":["zlib", {"name":"libfoo", "default-features":false,
        "features":["static", {"name":"threads", "platform":"linux"}],
        "platform":"!uwp & (windows | linux)", "version>=":"2.0"}],
      "features":{"ssl":{"description":"TLS", "dependencies":["openssl"]},
                  "tools":{"description":"Tools", "dependencies":[]}}
    })json");
    const Json normalized = normalize_vcpkg_feature_manifest(manifest);
    assert(normalized.at("version").at("scheme") == "version-semver");
    assert(normalized.at("version").at("port-version") == 2);
    assert(normalized.at("default-features").at(1).at("platform") == "windows");
    const auto& deps = normalized.at("dependencies");
    assert(deps.at(0).at("name") == "zlib");
    assert(deps.at(0).at("default-features") == true);
    assert(deps.at(1).at("default-features") == false);
    assert(deps.at(1).at("features").at(1).at("platform") == "linux");
    assert(deps.at(1).at("platform") == "!uwp & (windows | linux)");
    assert(deps.at(1).at("version>=") == "2.0");
    assert(normalized.at("features").at("ssl").at("dependencies").at(0).at("name") == "openssl");
    assert(normalized.at("features").at("tools").at("dependencies").empty());
    assert(normalized.at("source") == manifest);
}

void test_absence_and_empty() {
    Json manifest = Json::parse(R"({"name":"sample","version":"1"})");
    Json absent = normalize_vcpkg_feature_manifest(manifest);
    assert(absent.at("features").is_null());
    assert(absent.at("default-features").is_null());
    assert(absent.at("dependencies").is_null());
    manifest["features"] = Json::object();
    manifest["default-features"] = Json::array();
    manifest["dependencies"] = Json::array();
    Json empty = normalize_vcpkg_feature_manifest(manifest);
    assert(empty.at("features").is_object() && empty.at("features").empty());
    assert(empty.at("default-features").is_array() && empty.at("default-features").empty());
    assert(empty.at("dependencies").is_array() && empty.at("dependencies").empty());
}

void test_version_schemes_and_exact_snapshot_matching() {
    const Json db = Json::parse(R"json({"versions":[
      {"version":"1.0", "port-version":1, "git-tree":"tree-a"},
      {"version":"1.0", "port-version":0, "git-tree":"tree-b"},
      {"version-string":"1.0", "port-version":1, "git-tree":"tree-c"},
      {"version-date":"2024-01-01", "git-tree":"tree-d"},
      {"version-semver":"1.0.0", "git-tree":"tree-e"}
    ]})json");
    const Json manifest = Json::parse(R"({"name":"sample","version":"1.0","port-version":1,"features":{}})");
    const std::vector<VcpkgFeatureSnapshot> snapshots{{db.at("versions").at(0), manifest}};
    const Json records = normalize_vcpkg_feature_versions("sample", db, snapshots);
    assert(records.size() == 5);
    assert(records.at(0).at("featureMetadata").at("features").is_object());
    assert(records.at(0).at("version").at("port-version") == 1);
    for (std::size_t i = 1; i < records.size(); ++i)
        assert(records.at(i).at("featureMetadata").is_null());
    assert(records.at(2).at("version").at("scheme") == "version-string");
    assert(records.at(3).at("version").at("scheme") == "version-date");
    assert(records.at(4).at("version").at("scheme") == "version-semver");
    assert(records.at(0).at("source").at("git-tree") == "tree-a");

    Json other_tree = db.at("versions").at(0);
    other_tree["git-tree"] = "other-tree";
    const auto unmatched = normalize_vcpkg_feature_versions("sample", db, {{other_tree, manifest}});
    assert(unmatched.at(0).at("featureMetadata").is_null());
}

void test_platforms_and_invalid_inputs() {
    const Json manifest = Json::parse(R"json({"name":"sample","version-date":"2025-01-01",
      "dependencies":[{"name":"win", "platform":"windows & !arm"},
                      {"name":"unix", "platform":"linux | osx", "features":["core"]}],
      "features":{"extra":{"supports":"!emscripten", "dependencies":[
        {"name":"helper", "platform":"x64", "default-features":false}]}}})json");
    const auto normalized = normalize_vcpkg_feature_manifest(manifest);
    assert(normalized.at("dependencies").at(0).at("platform") == "windows & !arm");
    assert(normalized.at("features").at("extra").at("supports") == "!emscripten");
    assert(normalized.at("features").at("extra").at("dependencies").at(0).at("platform") == "x64");
    Json invalid = manifest;
    invalid["dependencies"] = Json::parse(R"([{"name":"x","default-features":"false"}])");
    bool rejected = false;
    try { (void)normalize_vcpkg_feature_manifest(invalid); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    const Json db = Json::parse(R"({"versions":[{"version-date":"2025-01-01","git-tree":"a"}]})");
    Json wrong = manifest;
    wrong["version-date"] = "2025-01-02";
    rejected = false;
    try { (void)normalize_vcpkg_feature_versions("sample", db, {{db.at("versions").at(0), wrong}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}

} // namespace

int main() {
    test_manifest_features();
    test_absence_and_empty();
    test_version_schemes_and_exact_snapshot_matching();
    test_platforms_and_invalid_inputs();
}
