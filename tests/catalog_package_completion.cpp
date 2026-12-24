// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_package_completion.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
#include <set>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id, const char* provider, const char* registry,
            const char* version, const char* architecture) {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "opaque-fixture-value"},
        {"identity", {{"provider", provider}, {"registry", registry}, {"name", "Alpha"},
                      {"version", version}, {"revision", "observed-r1"}, {"variant", {{"arch", architecture}}}}},
        {"package", {{"format", "cx-package/1"}, {"name", "Alpha"}, {"version", version}}},
        {"capability", "metadata-only"}, {"conditions", {{"platform", "declared"}}}};
}
}
int main() {
    Catalog a, b;
    a.root = path("source-one"); b.root = path("source-two");
    a.manifest = {{"snapshotId", "one"}};
    b.manifest = {{"snapshotId", "two"}};
    a.records = Json::array({record("p-v1-x64", "p", "r", "1", "x64"),
                            record("p-v1-arm64", "p", "r", "1", "arm64"),
                            record("p-v2-x64", "p", "r", "2", "x64")});
    b.records = Json::array({record("q-v1-x64", "q", "r", "1", "x64"),
                            record("p-other-registry", "p", "elsewhere", "1", "x64")});
    Query query; query.text = "alP"; query.limit = 20;
    const auto all = complete_catalog_packages({a,b}, query);
    assert(all.at("ok") == true && all.at("matching") == 5 && all.at("returned") == 5);
    assert(all.at("consumptionAllowed") == false && all.at("sources").size() == 2);
    std::set<string> identities;
    for (const auto& item : all.at("items")) {
        identities.insert(item.at("id").get<string>());
        assert(item.at("identity").at("variant").is_object());
        assert(item.at("identity").at("revision") == "observed-r1");
        assert(item.at("capability") == "metadata-only");
    }
    assert(identities.size() == 5);
    query.provider = "p"; query.registry = "r"; query.version = "1";
    const auto qualified = complete_catalog_packages({a,b}, query);
    assert(qualified.at("matching") == 2);
    query.limit = 1;
    assert(complete_catalog_packages({a,b}, query).at("truncated") == true);
    query.limit = 20;
    CatalogCompletionBounds bounds; bounds.max_items = 1;
    assert(complete_catalog_packages({a,b}, query, bounds).at("returned") == 1);
    bounds.max_records = 4;
    const auto exceeded = complete_catalog_packages({a,b}, query, bounds);
    assert(exceeded.at("ok") == false && exceeded.at("items").empty());
    query.text = "not-an-observed-package";
    assert(complete_catalog_packages({a,b}, query).at("matching") == 0);

    Temp directory;
    const auto file = directory.dir / "view.json";
    write(file, Json{{"format", "cx-catalog-view/1"}, {"manifest", a.manifest}, {"records", a.records}}.dump());
    const auto normal = dispatch_catalog_flow("complete", {{"catalogs", Json::array({u8(file)})},
        {"text", "AL"}, {"provider", "p"}, {"registry", "r"}, {"version", "2"}, {"limit", 5}});
    assert(normal.at("returned") == 1 && normal.at("items")[0].at("id") == "p-v2-x64");
}
