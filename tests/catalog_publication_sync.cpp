// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_publication_sync.hpp"
#include <cassert>
#include <chrono>
#include <fstream>
#include <stdexcept>

using namespace cx;
using namespace cx::upstream_native;
namespace {
class TemporaryDirectory {
    Path root;
public:
    TemporaryDirectory() {
        const auto base = fs::temp_directory_path();
        const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i < 1000; ++i) {
            auto p = base / ("cx-publication-sync-test-" + std::to_string(tick) + "-" + std::to_string(i));
            if (fs::create_directory(p)) { root = p; return; }
        }
        throw std::runtime_error("cannot create temporary fixture");
    }
    const Path& path() const { return root; }
    ~TemporaryDirectory() { std::error_code ec; fs::remove_all(root, ec); }
};
void put(const Path& file, const string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << text;
    out.close();
    if (!out) throw std::runtime_error("cannot write fixture");
}
template<class F> void expect_failure(F action) {
    bool failed = false;
    try { action(); } catch (const std::exception&) { failed = true; }
    assert(failed);
}
// Produce the fixture with the same planner used by the local publisher.
Path make_source(const Path& root) {
    Catalog catalog;
    catalog.manifest = {{"snapshotId", "v1"}, {"sources", Json::array()}};
    catalog.coverage = {{"status", "local-test"}};
    ShardPlanOptions options;
    options.observation_records = true;
    const auto plan = plan_catalog_shards(catalog, options);
    const auto source = root / "source";
    const string relative = "snapshots/snapshot-7631";
    for (const auto& [name, bytes] : plan.files) put(source / path(relative) / path(name), bytes);
    put(source / "publication.json", Json{{"format", "cx-catalog-publication/1"},
        {"activeSnapshot", "v1"}, {"snapshots", Json::array({{{"id", "v1"}, {"path", relative}}})}}.dump());
    put(source / path(relative) / "payload.bin", "must not be copied");
    return source;
}
}

int main() {
    TemporaryDirectory temp;
    const auto source = make_source(temp.path());
    const auto destination = temp.path() / "destination";
    const auto installed = sync_catalog_publication(source, destination);
    assert(installed.at("available") == true);
    assert(installed.at("activeSnapshot") == "v1");
    assert(installed.at("resumed") == false);
    assert(installed.at("totalBytes") == installed.at("copiedBytes"));
    assert(installed.at("totalBytes").get<std::size_t>() > 0);
    assert(!fs::exists(destination / "snapshots" / "snapshot-7631" / "payload.bin"));
    assert(select_catalog_publication(destination).publication.at("snapshotId") == "v1");

    const auto resumed = sync_catalog_publication(source, destination, "v1");
    assert(resumed.at("resumed") == true);
    assert(resumed.at("copiedBytes") == 0);
    assert(resumed.at("totalBytes") == installed.at("totalBytes"));

    expect_failure([&] { sync_catalog_publication(source, source / "nested"); });
    expect_failure([&] { sync_catalog_publication(source, temp.path() / "missing", "absent"); });
    Bounds tiny;
    tiny.max_total_bytes = 1;
    expect_failure([&] { sync_catalog_publication(source, temp.path() / "limited", {}, tiny); });
    assert(!fs::exists(temp.path() / "limited" / "publication.json"));

    const auto occupied = temp.path() / "occupied";
    put(occupied / "unrelated.txt", "keep");
    expect_failure([&] { sync_catalog_publication(source, occupied); });
    assert(fs::exists(occupied / "unrelated.txt"));
    assert(!fs::exists(occupied / "publication.json"));
}
