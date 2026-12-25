// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local_data.hpp"
#include "catalog_local_publication.hpp"
#include "catalog_read_detail.hpp"
#include <set>
namespace cx_index_local {
namespace {
using namespace cx;
using namespace cx::upstream_native;
using namespace cx::upstream_native::catalog_read_detail;
Json known_state(const Json& object, const char* field) {
    if (!object.is_object() || !object.contains(field)) return "unknown";
    const Json& state = object.at(field);
    for (const char* value : {"complete","partial","blocked","sample","failed","unknown"})
        if (state == value) return state;
    return "unknown";
}
Json observed_scope(const Json& object, const char* field) {
    if (object.is_object() && object.contains(field) && object.at(field).is_string()) return object.at(field);
    return nullptr;
}
Json coverage_projection(const Json& manifest) {
    const auto declared=manifest.value("coverage",Json::object());
    Json sources=Json::array();
    if (manifest.contains("sources") && manifest.at("sources").is_array()) {
        for (const auto& source:manifest.at("sources")) {
            if (!source.is_object()) continue;
            bool named=true;
            for(const char* key:{"id","provider","registry"})
                if(!source.contains(key)||!source.at(key).is_string()||source.at(key).get_ref<const string&>().empty()) named=false;
            if(!named) continue;
            const auto raw=source.value("coverage",Json::object());
            // Do not infer completeness from the legacy currentCatalog boolean,
            // target list or combined-local-inputs summary.
            sources.push_back({{"sourceId",source.at("id")},{"provider",source.at("provider")},
                {"registry",source.at("registry")},{"current",known_state(raw,"current")},
                {"history",known_state(raw,"history")},{"target",known_state(raw,"target")},
                {"requestedScope",observed_scope(raw,"requestedScope")},
                {"actualScope",observed_scope(raw,"actualScope")},{"observedRecordCount",nullptr}});
        }
    }
    return {{"scopeBasis","declared-sources-only"},{"status",known_state(declared,"status")},{"sources",std::move(sources)}};
}

Json response_base(const string& id,const Json& coverage,const char* kind) {
    return {{"format","cx-catalog-http/1"},{"kind",kind},{"snapshotId",id},
            {"coverage",coverage},{"warnings",Json::array()}};
}

}
using namespace cx;
using namespace cx::upstream_native;
using namespace cx::upstream_native::catalog_read_detail;
std::expected<LocalPublicationSnapshot,ReadError> read_local_publication_snapshot(const std::filesystem::path& root,const std::string& id) {
 try {
    const Bounds bounds{};
    const auto selected=select_catalog_publication(root,id,bounds);
    if(selected.publication.is_null())fail("catalog_publication_required","explicit publication root required");
    const auto actual=selected.publication.at("snapshotId").get<string>();
    const auto file=checked_file(selected.path,Json("catalog.json"),"publication manifest");
    auto raw=parse_json(read_bounded(file,bounds.max_manifest_bytes,"publication manifest"),"publication manifest",bounds.max_depth);
    if(!observation_catalog(raw)||raw.value("snapshotId",string{})!=actual||
       !raw.contains("compression")||(raw.at("compression")!="none"&&raw.at("compression")!="gzip")||
       !raw.contains("shards")||!raw.at("shards").is_array())
        fail("catalog_publication_schema","selected observation manifest is not current");
    Json references=Json::array();std::set<string> paths;
    for(size_t i=0;i<raw.at("shards").size();++i){
        const auto& entry=raw.at("shards").at(i);
        require_string(entry,"path");require_string(entry,"provider");
        (void)relative_path(entry.at("path"),"publication shard");
        const auto name=entry.at("path").get<string>();
        if(!paths.insert(name).second)fail("catalog_publication_schema","duplicate snapshot shard record");
        if(!entry.contains("compression")||(entry.at("compression")!="none"&&entry.at("compression")!="gzip"))
            fail("catalog_publication_schema","unsupported recorded compression");
        (void)unsigned_field(entry,"recordCount");(void)unsigned_field(entry,"uncompressedBytes");
        if(entry.at("compression")=="gzip")(void)unsigned_field(entry,"compressedBytes");
        // ID is snapshot-local immutable list position, not a path.
        references.push_back({{"shardId","shard-"+std::to_string(i)},{"path",name}});
    }
    auto coverage=coverage_projection(raw);
    auto current=response_base(actual,coverage,"current-snapshot");
    current["item"]={{"snapshotId",actual},{"coverage",coverage},{"publishedAt",nullptr}};
    auto manifest=response_base(actual,coverage,"manifest-detail");
    manifest["manifest"]=std::move(raw);manifest["shards"]=std::move(references);
    return LocalPublicationSnapshot{actual,current.dump(),manifest.dump()};
 }catch(const cx::internal::Failure& error){
    return std::unexpected(error.code=="catalog_publication_snapshot_missing"
                               ?ReadError::snapshot_not_found:ReadError::publication_unavailable);
 }catch(const std::exception&){
    return std::unexpected(ReadError::publication_unavailable);
 }
}

}
