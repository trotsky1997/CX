// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <cassert>
#include <system_error>

namespace {
using namespace cx;
using namespace cx::upstream_native;

void expect_failure(const Path& index, const Bounds& bounds, const string& expected_code) {
    bool caught = false;
    try {
        (void)native_index_catalog(index, bounds);
    } catch (const internal::Failure& failure) {
        caught = true;
        assert(failure.code == expected_code);
    }
    assert(caught);
}

void write_index(const Path& path, const string& text) {
    write(path, text);
}
} // namespace

int main() {
    using namespace cx;
    using namespace cx::upstream_native;

    Temp temp;
    const Path root = temp.dir / "native-index-units";
    fs::create_directories(root);
    const Path index_file = root / "index.json";

    const Json first_release = {
        {"version", "1.2.3"},
        {"yanked", false},
        {"cpp", 23},
        {"metadataTarget", "host-x64"},
        {"source", {{"kind", "archive"}, {"location", "opaque-source-reference"}}},
        {"dependencies", Json::array({Json{{"name", "base"}, {"version", "^2"}}})},
        {"exports", Json::array({"include/widget.hpp", "widget"})},
        {"opaque", "preserved release metadata"}
    };
    const Json second_release = {
        {"version", "2.0.0"},
        {"yanked", true},
        {"source", {{"kind", "git"}, {"location", "opaque-second-reference"}}},
        {"deps", Json::array({"helper@1"})},
        {"exports", Json::array({"widget2"})}
    };
    const Json document = {
        {"format", "cx-index/1"},
        {"registry", {{"label", "unit-registry"}}},
        {"packages", {{"widget", {{"owner", "sample-owner"},
                                    {"versions", Json::array({first_release, second_release})}}}}}
    };
    write_index(index_file, document.dump());

    const Catalog catalog = native_index_catalog(root);
    assert(catalog.root == root);
    assert(catalog.records.size() == 2);
    assert(catalog.manifest.at("format") == "cx-index/1");
    assert(catalog.manifest.at("provider") == "cx");
    assert(catalog.manifest.at("registry") == "unit-registry");
    assert(catalog.manifest.at("packageCount") == 1);
    assert(catalog.manifest.at("recordCount") == 2);
    assert(catalog.manifest.at("yankedCount") == 1);
    assert(catalog.manifest.at("metadataOnly") == true);
    assert(catalog.manifest.at("resolverAuthorized") == false);

    const Json& first = catalog.records.at(0);
    assert(first.at("id") == "widget@1.2.3");
    assert(first.at("identity").at("provider") == "cx");
    assert(first.at("identity").at("registry") == "unit-registry");
    assert(first.at("identity").at("name") == "widget");
    assert(first.at("identity").at("version") == "1.2.3");
    assert(first.at("identity").at("nativeId") == "widget@1.2.3");
    assert(first.at("observed").at("yanked") == false);
    assert(first.at("observed").at("metadataOnly") == true);
    assert(first.at("observed").at("verified") == false);
    assert(first.at("observed").at("resolverAuthorized") == false);
    assert(first.at("package").at("owner") == "sample-owner");
    assert(first.at("package").at("cpp") == 23);
    assert(first.at("package").at("metadataTarget") == "host-x64");
    assert(first.at("package").at("release") == first_release);
    assert(first.at("package").at("source") == first_release.at("source"));
    assert(first.at("package").at("dependencies") == first_release.at("dependencies"));
    assert(first.at("package").at("exports") == first_release.at("exports"));

    const Json& second = catalog.records.at(1);
    assert(second.at("id") == "widget@2.0.0");
    assert(second.at("identity").at("registry") == "unit-registry");
    assert(second.at("identity").at("name") == "widget");
    assert(second.at("identity").at("version") == "2.0.0");
    assert(second.at("observed").at("yanked") == true);
    assert(second.at("package").at("yanked") == true);
    assert(second.at("package").at("release") == second_release);
    assert(second.at("package").at("dependencies") == second_release.at("deps"));
    assert(second.at("package").at("exports") == second_release.at("exports"));

    assert(catalog.coverage.at("mode") == "native-published-metadata-only");
    assert(catalog.coverage.at("metadataOnly") == true);
    assert(catalog.coverage.at("sourcePayloadsRead") == false);
    assert(catalog.coverage.at("resolverAuthorized") == false);
    assert(catalog.coverage.at("packageCount") == 1);
    assert(catalog.coverage.at("recordCount") == 2);
    assert(catalog.coverage.at("yankedCount") == 1);

    Bounds byte_bounds;
    byte_bounds.max_manifest_bytes = 8;
    expect_failure(root, byte_bounds, "limit_exceeded");

    Bounds total_bounds;
    total_bounds.max_total_bytes = 8;
    expect_failure(root, total_bounds, "limit_exceeded");

    Bounds depth_bounds;
    depth_bounds.max_depth = 2;
    expect_failure(root, depth_bounds, "limit_exceeded");

    Bounds record_bounds;
    record_bounds.max_records = 1;
    expect_failure(root, record_bounds, "limit_exceeded");

    const Path missing_index = temp.dir / "missing-native-index.json";
    expect_failure(missing_index, Bounds{}, "not_found");

    const Path directory_without_index = temp.dir / "directory-without-index";
    fs::create_directories(directory_without_index);
    expect_failure(directory_without_index, Bounds{}, "not_found");

    const Path regular_file_target = temp.dir / "not-a-directory";
    write_index(regular_file_target, "{}");
    expect_failure(regular_file_target / "index.json", Bounds{}, "invalid_path");

    const Path symlink_index = temp.dir / "symlink-index.json";
    std::error_code symlink_error;
    fs::create_symlink(index_file, symlink_index, symlink_error);
    if (!symlink_error) {
        expect_failure(symlink_index, Bounds{}, "invalid_path");
    }

    return 0;
}
