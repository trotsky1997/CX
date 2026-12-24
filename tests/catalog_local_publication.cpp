// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_local_publication.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include "../src/catalog_shard_reader.hpp"
#include "../src/catalog_offline_inputs.hpp"
#include "../src/catalog_collect.hpp"
#include "../src/catalog_read_detail.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id, const char* provider, const char* version, const char* name = "alpha") {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "opaque-native-provenance-kept-without-digest-work"},
        {"identity", {{"provider", provider}, {"registry", "local-registry"}, {"name", name}, {"version", version},
            {"revision", "original-revision"}, {"variant", {{"architecture", "x64"}}}}}, {"capability", "metadata-only"},
        {"sourceIds", Json::array({string("source-") + provider})},
        {"package", {{"format", "cx-package/1"}, {"id", id}, {"provider", provider}, {"registry", "local-registry"},
            {"name", name}, {"version", version}, {"dependencies", Json::array({{{"name", "beta"}, {"condition", "windows"}}})}}}};
}
Path view(const Path& root, const char* filename, Json records, const char* snapshot) {
    const auto file = root / filename;
    Json sources = Json::object();
    for (const auto& value : records) {
        const auto provider = value.at("identity").at("provider").get<string>();
        sources[provider] = {{"id", "source-" + provider}, {"provider", provider}, {"registry", "local-registry"}, {"snapshot", {{"revision", snapshot}}}};
    }
    Json declarations = Json::array(); for (const auto& value : sources) declarations.push_back(value);
    write(file, Json{{"format", "cx-catalog-view/1"}, {"manifest", {{"snapshotId", snapshot}, {"sources", std::move(declarations)}}},
        {"records", std::move(records)}, {"coverage", {{"status", "partial"}, {"complete", false}, {"reason", "explicit fixture scope"}}}}.dump());
    return file;
}
template<class Work> void rejects(Work work) {
    bool rejected = false;
    try { work(); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
}
}
int main() {
    Temp temporary;
    const auto first = view(temporary.dir, "first.json", Json::array({record("p-one", "p", "1"), record("q-one", "q", "9")}), "input-first");
    const auto second = view(temporary.dir, "second.json", Json::array({record("p-two", "p", "2"), record("p-beta", "p", "1", "beta"), record("q-two", "q", "99")}), "input-second");
    const auto root = temporary.dir / "publication";
    const auto first_report = dispatch_catalog_flow("publish-local", {{"catalogs", Json::array({u8(first)})},
        {"destination", u8(root)}, {"snapshot", "release/one"}, {"maxRecordsPerShard", 1}});
    assert(first_report.at("written") == true && first_report.at("consumptionAllowed") == false);
    const auto index = Json::parse(read(root / "publication.json"));
    assert(index.at("format") == "cx-catalog-publication/1");
    assert(index.at("snapshots")[0].at("path").get<string>().find("release/one") == string::npos);
    assert(!path(index.at("snapshots")[0].at("path").get<string>()).is_absolute());
    dispatch_catalog_flow("publish-local", {{"catalogs", Json::array({u8(second)})}, {"destination", u8(root)},
        {"snapshot", "release-two"}, {"maxRecordsPerShard", 1}});
    Query query; query.provider = "p"; query.name = "alpha"; query.include_package = true;
    auto current = query_catalog_paths({root}, query);
    assert(current.at("ok") == true && current.at("records")[0].at("id") == "p-two");
    assert(current.at("publications")[0].at("snapshotId") == "release-two");
    assert(current.at("sources")[0].at("snapshotId") == "release-two");
    const auto old = query_catalog_paths({root}, query, {}, "release/one");
    assert(old.at("records")[0].at("id") == "p-one");
    assert(old.at("records")[0].at("capability") == "metadata-only");
    assert(old.at("records")[0].at("identity").at("revision") == "original-revision");
    assert(old.at("records")[0].at("identity").at("variant").at("architecture") == "x64");
    assert(old.at("records")[0].at("sourceIds") == Json::array({"source-p"}));
    const auto old_selection = select_catalog_publication(root, "release/one");
    const auto old_manifest = Json::parse(read(old_selection.path / "catalog.json"));
    assert(old_manifest.at("sources")[0].at("snapshot").at("revision") == "input-first");
    assert(old_manifest.at("coverage").at("inputs")[0].at("complete") == false);
    query.operation = "dependencies";
    const auto dependencies = query_catalog_paths({root}, query, {}, "release/one");
    assert(dependencies.at("records")[0].at("dependencies")[0].at("condition") == "windows");
    assert(query_catalog_paths({root}, query, {}, "absent").at("ok") == false);
    rejects([&] { publish_catalog_local({first}, root, "release-two"); });
    assert(Json::parse(read(root / "publication.json")).at("activeSnapshot") == "release-two");
    rejects([&] { publish_catalog_local({first}, temporary.dir, "overlap"); });
    const auto info = dispatch_catalog_flow("publication-info", {{"catalogs", Json::array({u8(root)})}, {"snapshot", "release/one"}});
    assert(info.at("recordsRead") == false && info.at("publication").at("snapshots").size() == 2);
    const auto moved = temporary.dir / "moved";
    fs::rename(root, moved);
    query.operation = "search"; query.id = "p-two";
    const auto selected = select_catalog_publication(moved);
    auto snapshot_manifest = Json::parse(read(selected.path / "catalog.json"));
    for (const auto& shard : snapshot_manifest.at("shards")) if (shard.at("recordIds") != Json::array({"p-two"}))
        fs::remove(selected.path / path(shard.at("path").get<string>()));
    const auto offline = offline_catalog_query_plan(moved, {string("p"), string("p-two")});
    assert(offline.at("complete") == true && offline.at("readableShards").size() == 1);
    current = query_catalog_paths({moved / "publication.json"}, query);
    assert(current.at("ok") == true && current.at("returned") == 1 && current.at("shards").at("read") == 1);
    assert(current.at("shards").at("skippedProvider") == 1 && current.at("shards").at("skippedRecordId") == 1);
    query.provider.clear(); query.name.clear(); query.id.clear();
    current = query_catalog_paths({moved}, query);
    assert(current.at("ok") == false && current.at("incomplete") == true && current.at("shards").at("missing") == 2);
    // Ordinary v1 shard paths retain their provider-selective reader even with
    // an explicit snapshot. No unrelated shard needs to be eagerly loaded.
    query.provider = "p"; query.id = "p-two";
    assert(query_catalog_paths({selected.path}, query, {}, "release-two").at("ok") == true);
    assert(query_catalog_paths({selected.path}, query, {}, "wrong").at("ok") == false);
    snapshot_manifest["snapshotId"] = "different-snapshot";
    write(selected.path / "catalog.json", snapshot_manifest.dump());
    assert(query_catalog_paths({moved}, query).at("ok") == false);
    // The ordinary collector emits metadata observations with no digest. Its
    // exact record is portable through the separate observation contract.
    CollectionInput observed_input{"local-registry", "source-observation", {}};
    CollectionBuilder builder(observed_input, "p", {});
    builder.add("actual", "3", "native-actual", "r3", Json::object(), Json::array(), Json::object(), "metadata.json");
    const auto observed = builder.finish("explicit local fixture");
    assert(!observed.records[0].contains("recordSha256"));
    rejects([&] { catalog_read_detail::record_shape(observed.records[0]); });
    const auto observation_view = view(temporary.dir, "observation.json", observed.records, "source-observation");
    const auto observation_root = temporary.dir / "observation-publication";
    publish_catalog_local({observation_view}, observation_root, "observation-one");
    query.name.clear(); query.id.clear();
    const auto actual = query_catalog_paths({observation_root}, query);
    assert(actual.at("ok") == true && actual.at("records")[0].at("identity").at("name") == "actual");
    const auto observation_directory = select_catalog_publication(observation_root).path;
    assert(Json::parse(read(observation_directory / "catalog.json")).at("format") == "cx-catalog-observation-shards/1");
    assert(load_catalog_input(observation_root).records[0].at("observed").at("resolverAuthorized") == false);
    auto unauthorized = observed.records;
    unauthorized[0]["capability"] = "native-material";
    const auto unauthorized_view = view(temporary.dir, "material.json", std::move(unauthorized), "material-input");
    rejects([&] { publish_catalog_local({unauthorized_view}, temporary.dir / "material-output", "forbidden-material"); });
}
