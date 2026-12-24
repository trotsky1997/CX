// SPDX-License-Identifier: Apache-2.0
#include "catalog_collection_bundle.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
namespace fs = std::filesystem;
using cx::Json;
using cx::string;

struct TemporaryDirectory {
    fs::path path;
    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("cx-catalog-bundle-" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TemporaryDirectory() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_file(const fs::path& path, const string& contents) {
    std::ofstream stream(path, std::ios::binary);
    assert(stream);
    stream << contents;
    assert(stream.good());
}
} // namespace

int main() {
    using cx::upstream_native::collect_catalog_snapshot_bundle;
    TemporaryDirectory temp;
    const auto bcr = temp.path / "bcr";
    const auto winget = temp.path / "winget";
    fs::create_directories(bcr);
    fs::create_directories(winget);
    // Both files are deliberately malformed provider metadata. Each local
    // collector reports its own issue, allowing the bundle behavior to be
    // exercised without network access or package materialization.
    write_file(bcr / "MODULE.bazel", "module(");
    write_file(winget / "fixture.yaml", "PackageIdentifier: [\n");

    Json request{{"requests", Json::array({
        Json{{"provider", "bcr"}, {"registry", "fixture-bcr"},
             {"snapshot", "bcr-snapshot-1"}, {"source", bcr.string()}},
        Json{{"provider", "winget"}, {"registry", "fixture-winget"},
             {"snapshot", "winget-snapshot-1"}, {"source", winget.string()}}
    })}};

    const Json result = collect_catalog_snapshot_bundle(request);
    assert(result.at("format") == "cx-catalog-view/1");
    assert(result.at("manifest").at("sources").size() == 2);
    assert(result.at("manifest").at("sources").at(0).at("provider") == "bcr");
    assert(result.at("manifest").at("sources").at(0).at("registry") == "fixture-bcr");
    assert(result.at("manifest").at("sources").at(1).at("provider") == "winget");
    assert(result.at("manifest").at("sources").at(1).at("registry") == "fixture-winget");
    assert(result.at("coverage").at("requestedSources") == 2);
    assert(result.at("coverage").at("complete") == false);
    assert(result.at("issues").size() >= 1);
    assert(result.at("materialized") == false);
    assert(result.at("consumptionAllowed") == false);
}
