// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_flow_dispatch.hpp"
#include "../src/catalog_local_publication.hpp"
#include "../src/catalog_gzip_writer.hpp"
#include "../src/catalog_shard_reader.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
template<class Work> void rejects(Work work) { bool rejected = false; try { work(); } catch (const std::exception&) { rejected = true; } assert(rejected); }
Json repodata(const char* version) {
    return {{"info", {{"subdir", "linux-64"}}}, {"packages", {{string("alpha-") + version + "-b0.tar.bz2", {{"name", "alpha"}, {"version", version}, {"build", "b0"}, {"build_number", 0}, {"depends", Json::array({"beta >=1"})}}}}},
        {"packages.conda", Json::object()}, {"removed", Json::array()}};
}
}
int main() {
    Temp arena; const auto input = arena.dir / "repodata.json.gz";
    write(input, encode_catalog_gzip(repodata("1").dump(), 65536, 65536));
    Json request{{"snapshot", "bundle-one"}, {"requests", Json::array({
        {{"id", "conda-input"}, {"provider", "conda"}, {"registry", "Registry"}, {"snapshot", "source-one"}, {"source", u8(input)}, {"adapter", "conda-removed-versions"}},
        {{"id", "missing-input"}, {"provider", "vcpkg"}, {"registry", "registry"}, {"snapshot", "missing-source"}, {"source", u8(arena.dir / "missing")}}})}};
    const auto before = dispatch_catalog_flow("collect-bundle", request);
    assert(before.at("ok") == false && before.at("records").size() == 1 && before.at("manifest").at("sources").size() == 2);
    assert(before.at("coverage").at("complete") == false && before.at("coverage").at("completeForInput") == false);
    assert(before.at("records")[0].at("sourceIds") == Json::array({"conda-input"}));
    assert(before.at("manifest").at("sources")[0].at("coverage").at("metadataInputs")[0].at("logicalPath") == "repodata.json");
    const auto old_view = arena.dir / "before.json", new_view = arena.dir / "after.json";
    write(old_view, before.dump());
    const auto publication = arena.dir / "publication", installed = arena.dir / "installed";
    const auto published = dispatch_catalog_flow("publish-local", {{"catalogs", Json::array({u8(old_view)})}, {"destination", u8(publication)}, {"snapshot", "one"}, {"compression", "gzip"}});
    assert(published.at("compression") == "gzip");
    const auto selected = select_catalog_publication(publication, "one");
    auto manifest = Json::parse(read(selected.path / "catalog.json"));
    assert(manifest.at("shards")[0].at("compression") == "gzip");
    manifest["local-note"] = "aaa"; write(selected.path / "catalog.json", manifest.dump());
    write(selected.path / "unlisted-file.bin", "not declared metadata");
    write(input, encode_catalog_gzip(repodata("2").dump(), 65536, 65536));
    request["snapshot"] = "bundle-two"; request["requests"][0]["snapshot"] = "source-two";
    const auto after = dispatch_catalog_flow("collect-bundle", request); write(new_view, after.dump());
    dispatch_catalog_flow("publish-local", {{"catalogs", Json::array({u8(new_view)})}, {"destination", u8(publication)}, {"snapshot", "two"}, {"compression", "gzip"}});
    const auto synchronized = dispatch_catalog_flow("sync-local", {{"source", u8(publication)}, {"destination", u8(installed)}, {"snapshot", "one"}});
    assert(synchronized.at("activeSnapshot") == "one" && synchronized.at("available") == true);
    assert(!fs::exists(select_catalog_publication(installed).path / "unlisted-file.bin"));
    Query query; query.provider = "conda"; query.operation = "dependencies"; query.name = "alpha";
    const auto found = query_catalog_paths({installed}, query);
    assert(found.at("ok") == true && found.at("records")[0].at("identity").at("version") == "1");
    assert(found.at("records")[0].at("dependencies")[0].at("name") == "beta");
    assert(!found.at("sources")[0].at("issues").empty());
    const auto resumed = dispatch_catalog_flow("sync-local", {{"source", u8(publication)}, {"destination", u8(installed)}, {"snapshot", "one"}});
    assert(resumed.at("resumed") == true && resumed.at("copiedBytes") == 0);
    const auto delta = dispatch_catalog_flow("union-delta", {{"before", {{"catalog", u8(publication)}, {"snapshot", "one"}}}, {"after", {{"catalog", u8(publication)}, {"snapshot", "two"}}}});
    assert(delta.at("added").size() == 1 && delta.at("withdrawn").empty() && !delta.at("issues").empty());
    manifest["local-note"] = "bbb"; write(selected.path / "catalog.json", manifest.dump());
    rejects([&] { dispatch_catalog_flow("sync-local", {{"source", u8(publication)}, {"destination", u8(installed)}, {"snapshot", "one"}}); });
    const auto active = select_catalog_publication(publication, "two");
    const auto current_manifest = Json::parse(read(active.path / "catalog.json"));
    fs::remove(active.path / path(current_manifest.at("shards")[0].at("path").get<string>()));
    rejects([&] { dispatch_catalog_flow("sync-local", {{"source", u8(publication)}, {"destination", u8(installed)}, {"snapshot", "two"}}); });
    assert(select_catalog_publication(installed).publication.at("snapshotId") == "one");
}
