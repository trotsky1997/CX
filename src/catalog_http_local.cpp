// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_local_data.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/conditional.hpp>
#include <cx/api/parameters.hpp>
#include <cx/http/conditions.hpp>
#include <cx/http/problem.hpp>
#include <cx/json.hpp>
#include <algorithm>
#include <string_view>
#include <optional>
#include <functional>
#include <charconv>
#include <set>
namespace cx_index_local {
namespace {
std::string opaque_tag(const std::string& snapshot,bool current) {
    // Reversible encoded identity, not a content digest. Snapshot publication
    // is immutable under the existing local publisher contract.
    std::string tag=current?"cx-current-v1-":"cx-manifest-v1-";
    static constexpr char digits[]="0123456789abcdef";
    for(unsigned char c:snapshot){tag+=digits[c>>4];tag+=digits[c&15];}
    return tag;
}

cx::http::Response json_response(std::string_view text,unsigned status=200,const char* media="application/json") {
    cx::http::Response response;
    response.status=status;
    response.reason=std::string(cx::http::default_reason_phrase(status));
    response.body.reserve(text.size());
    for(unsigned char c:text)response.body.push_back(static_cast<std::byte>(c));
    (void)response.headers.set("Content-Type",media);
    return response;
}
cx::http::Response problem(unsigned status,const char* code,const char* detail,
                           std::optional<std::string_view> snapshot=std::nullopt) {
    cx::json::object body{{"type",std::string("urn:cx:problem:")+code},
        {"title",std::string(cx::http::default_reason_phrase(status))},
        {"status",static_cast<int>(status)},{"code",code},{"detail",detail},
        {"snapshotId",snapshot?cx::json::value(std::string(*snapshot)):cx::json::value(nullptr)}};
    auto response=json_response(cx::json::stringify(body),status,"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response conditional_json(const cx::api::RequestContext& context,
                                     const cx::http::EntityTag& tag,std::string_view selected_id,
                                     std::string_view selected_body,const char* cache_policy){
    // If-None-Match permits a comma-separated list across field lines.
    // Preserve order and enforce the existing parser's combined byte budget.
    const auto fields=context.request().headers.all("If-None-Match");
    std::optional<std::string> combined;
    for(const auto field:fields){
        if(!combined)combined.emplace();
        else combined->push_back(',');
        if(combined->size()>cx::http::max_condition_bytes||
           field.size()>cx::http::max_condition_bytes-combined->size())
            return problem(400,"invalid-conditional","Invalid If-None-Match header.",selected_id);
        combined->append(field);
    }
    const auto condition=cx::http::evaluate_conditions(context.request().method,
        std::nullopt,combined?std::optional<std::string_view>{*combined}:std::nullopt,tag);
    if(condition==cx::http::ConditionalStatus::invalid_condition)
        return problem(400,"invalid-conditional","Invalid If-None-Match header.",selected_id);
    cx::http::Response response;
    if(condition==cx::http::ConditionalStatus::not_modified){
        response.status=304;response.reason="Not Modified";
    }else{
        response=json_response(selected_body);
    }
    (void)response.headers.set("ETag",cx::api::entity_tag_value(tag));
    // This is loopback only; exact immutable identity is retained.
    (void)response.headers.set("Cache-Control",cache_policy);
    return response;
}

struct ReadReply{std::string id,body;};
using ReadFn=std::function<std::expected<ReadReply,ReadError>(const std::string&)>;
cx::http::Response read_route(const cx::api::RequestContext& context,const ReadFn& reader,bool current) {
    // No filters are defined for these paths, including no duplicate current alias.
    if(!context.query().empty())return problem(400,"invalid-query","This endpoint accepts no query parameters.");
    std::string requested;
    if(!current) {
        const auto id=context.path_param("snapshotId");
        if(!id||id->empty()||id->size()>64||std::any_of(id->begin(),id->end(),[](unsigned char c){return c<32||c==127;}))
            return problem(400,"invalid-snapshot","Supply a valid published snapshot ID.");
        requested=std::string(*id);
    }
    try {
        // Pin once before evaluating a conditional header or constructing body.
        const auto result=reader(requested);
        if(!result){
            if(result.error()==ReadError::snapshot_not_found)
                return problem(404,"snapshot-not-found","Snapshot is not present in the selected publication.",requested);
            if(result.error()==ReadError::database_busy)
                return problem(503,"database-busy","The catalog database is temporarily busy.");
            if(result.error()==ReadError::invalid_database)
                return problem(503,"database-invalid","The catalog database is unavailable.");
            return problem(503,"publication-unavailable","The selected local publication is unavailable.",
                           requested.empty()?std::nullopt:std::optional<std::string_view>{requested});
        }
        const auto& selected=*result;
        const cx::http::EntityTag tag{opaque_tag(selected.id,current),true};
        return conditional_json(context,tag,selected.id,selected.body,
             current?"private, max-age=0, must-revalidate":"private, max-age=31536000, immutable");
    }catch(const std::exception&){
        return problem(503,"publication-unavailable","The selected local publication is unavailable.",
                       requested.empty()?std::nullopt:std::optional<std::string_view>{requested});
    }
}
cx::http::Response package_problem(ReadError error,const std::string& snapshot){
    const auto bound=snapshot.empty()?std::nullopt:std::optional<std::string_view>{snapshot};
    switch(error){
    case ReadError::invalid_query:return problem(400,"invalid-query","Invalid package query or cursor.",bound);
    case ReadError::cursor_conflict:return problem(409,"cursor-conflict","Use the original snapshot and query filters.",bound);
    case ReadError::unsupported_query:return problem(422,"unsupported-query","Package query is outside this supported scope.",bound);
    case ReadError::snapshot_not_found:return problem(404,"snapshot-not-found","Snapshot is not present in the selected publication.",bound);
    case ReadError::database_busy:return problem(503,"database-busy","The catalog database is temporarily busy.",bound);
    case ReadError::invalid_database:return problem(503,"database-invalid","The catalog database is unavailable.",bound);
    default:return problem(503,"publication-unavailable","The selected publication is unavailable.",bound);
    }
}
cx::http::Response packages_route(const cx::api::RequestContext& context,
                                 const std::filesystem::path& database,const std::string& channel,bool suggestions=false){
    PackageQuery query;std::string requested;std::set<std::string> seen;
    for(const auto& entry:context.query().entries()){
        if(!entry.value||!seen.insert(entry.key).second)return package_problem(ReadError::invalid_query,requested);
        const auto& value=*entry.value;
        if(suggestions && entry.key!="query" && entry.key!="snapshot" && entry.key!="provider" &&
           entry.key!="registry" && entry.key!="limit")return package_problem(ReadError::invalid_query,requested);
        if(entry.key=="target"||entry.key=="capability")
            return package_problem(ReadError::unsupported_query,requested);
        if(entry.key=="query")query.query=value;
        else if(entry.key=="snapshot"){
            if(value.empty()||value.size()>64)return package_problem(ReadError::invalid_query,requested);
            requested=value;
        }else if(entry.key=="cursor"){
            if(value.empty())return package_problem(ReadError::invalid_query,requested);
            query.cursor=value;
        }else if(entry.key=="provider"||entry.key=="registry"||entry.key=="name"||entry.key=="sort"){
            if(value.empty())return package_problem(ReadError::invalid_query,requested);
            if(entry.key=="provider")query.provider=value;
            else if(entry.key=="registry")query.registry=value;
            else if(entry.key=="name")query.name=value;
            else query.sort=value;
        }else if(entry.key=="limit"){
            auto result=std::from_chars(value.data(),value.data()+value.size(),query.limit);
            if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||query.limit==0||query.limit>100)
                return package_problem(ReadError::invalid_query,requested);
        }else return package_problem(ReadError::invalid_query,requested);
    }
    if(query.cursor&&requested.empty())return package_problem(ReadError::invalid_query,requested);
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto transaction=SqliteSnapshotReader::open(database,channel,requested);
    if(!transaction)return package_problem(transaction.error(),requested);
    auto page=suggestions?transaction->suggestions(query):transaction->packages(query);
    if(!page)return package_problem(page.error(),requested);
    auto response=json_response(page->json);
    // Query-qualified validators are a separate service scope: avoid falsely
    // accepting snapshot-only tags for distinct filters/cursors.
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response package_detail_route(const cx::api::RequestContext& context,
                                      const std::filesystem::path& database,const std::string& channel){
    auto package=cx::api::path_parameter<std::string>(context,"packageId");
    if(!package||package->empty()||package->size()>512)return package_problem(ReadError::invalid_query,"");
    for(unsigned char c:*package)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    std::string requested;
    for(const auto& entry:context.query().entries()){
        if(entry.key!="snapshot"||!entry.value||entry.value->empty()||!requested.empty()||entry.value->size()>64)
            return package_problem(ReadError::invalid_query,requested);
        requested=*entry.value;
    }
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto reader=SqliteSnapshotReader::open(database,channel,requested);
    if(!reader)return package_problem(reader.error(),requested);
    auto detail=reader->package_detail(*package);
    if(!detail)return package_problem(detail.error(),requested);
    auto response=json_response(detail->json,detail->status,detail->status==200?"application/json":"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response release_page_route(const cx::api::RequestContext& context,
                                    const std::filesystem::path& database,const std::string& channel){
    auto package=cx::api::path_parameter<std::string>(context,"packageId");
    if(!package||package->empty()||package->size()>512)return package_problem(ReadError::invalid_query,"");
    for(unsigned char c:*package)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    ReleaseQuery query;std::string requested;std::set<std::string> seen;
    for(const auto& entry:context.query().entries()){
        if(!entry.value||entry.value->empty()||!seen.insert(entry.key).second)return package_problem(ReadError::invalid_query,requested);
        const auto& value=*entry.value;
        if(entry.key=="snapshot"){
            if(value.size()>64)return package_problem(ReadError::invalid_query,requested);
            requested=value;
        }else if(entry.key=="cursor")query.cursor=value;
        else if(entry.key=="limit"){
            auto result=std::from_chars(value.data(),value.data()+value.size(),query.limit);
            if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||query.limit==0||query.limit>100)
                return package_problem(ReadError::invalid_query,requested);
        }else if(entry.key=="sort"||entry.key=="target"||entry.key=="capability"||entry.key=="version")
            return package_problem(ReadError::unsupported_query,requested);
        else return package_problem(ReadError::invalid_query,requested);
    }
    if(query.cursor&&requested.empty())return package_problem(ReadError::invalid_query,requested);
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto reader=SqliteSnapshotReader::open(database,channel,requested);
    if(!reader)return package_problem(reader.error(),requested);
    auto page=reader->releases(*package,query);
    if(!page)return package_problem(page.error(),requested);
    auto response=json_response(page->json,page->status,page->status==200?"application/json":"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response release_detail_route(const cx::api::RequestContext& context,
                                      const std::filesystem::path& database,const std::string& channel){
    auto release=cx::api::path_parameter<std::string>(context,"releaseId");
    if(!release||release->empty()||release->size()>512)return package_problem(ReadError::invalid_query,"");
    for(unsigned char c:*release)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    std::string requested;
    for(const auto& entry:context.query().entries()){
        if(entry.key!="snapshot"||!entry.value||entry.value->empty()||!requested.empty()||entry.value->size()>64)
            return package_problem(ReadError::invalid_query,requested);
        requested=*entry.value;
    }
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto reader=SqliteSnapshotReader::open(database,channel,requested);
    if(!reader)return package_problem(reader.error(),requested);
    auto detail=reader->release_detail(*release);
    if(!detail)return package_problem(detail.error(),requested);
    // Exact release identity is the decoded native opaque ID, not the
    // package coordinate, version spelling, or encoded URI segment.
    if(!requested.empty()&&detail->status==200){
        const cx::http::EntityTag tag{"cx-release-detail-v1-"+opaque_tag(detail->id,false)+"-"+opaque_tag(*release,false),true};
        return conditional_json(context,tag,detail->id,detail->json,"private, max-age=0, must-revalidate");
    }
    auto response=json_response(detail->json,detail->status,detail->status==200?"application/json":"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response dependency_page_route(const cx::api::RequestContext& context,
                                       const std::filesystem::path& database,const std::string& channel,bool reverse=false){
    auto id=cx::api::path_parameter<std::string>(context,reverse?"packageId":"releaseId");
    if(!id||id->empty()||id->size()>512)return package_problem(ReadError::invalid_query,"");
    for(unsigned char c:*id)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    DependencyQuery query;std::string requested;std::set<std::string> seen;
    for(const auto& entry:context.query().entries()){
        if(!entry.value||entry.value->empty()||!seen.insert(entry.key).second)return package_problem(ReadError::invalid_query,requested);
        const auto& value=*entry.value;
        if(entry.key=="snapshot"){
            if(value.size()>64)return package_problem(ReadError::invalid_query,requested);
            requested=value;
        }else if(entry.key=="cursor")query.cursor=value;
        else if(entry.key=="role")query.role=value;
        else if(entry.key=="limit"){
            auto result=std::from_chars(value.data(),value.data()+value.size(),query.limit);
            if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||query.limit==0||query.limit>100)
                return package_problem(ReadError::invalid_query,requested);
        }else return package_problem(ReadError::invalid_query,requested);
    }
    if(query.cursor&&requested.empty())return package_problem(ReadError::invalid_query,requested);
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto reader=SqliteSnapshotReader::open(database,channel,requested);
    if(!reader)return package_problem(reader.error(),requested);
    auto page=reverse?reader->dependents(*id,query):reader->dependencies(*id,query);
    if(!page)return package_problem(page.error(),requested);
    auto response=json_response(page->json,page->status,page->status==200?"application/json":"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response source_route(const cx::api::RequestContext& context,
                              const std::filesystem::path& database,const std::string& channel,bool detail,bool history=false){
    std::string id,requested;SourceQuery query;std::set<std::string> seen;
    if(detail){
        auto source=cx::api::path_parameter<std::string>(context,"sourceId");
        if(!source||source->empty()||source->size()>512)return package_problem(ReadError::invalid_query,"");
        id=*source;for(unsigned char c:id)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    }
    for(const auto& entry:context.query().entries()){
        if(!entry.value||entry.value->empty()||!seen.insert(entry.key).second)return package_problem(ReadError::invalid_query,requested);
        const auto& value=*entry.value;
        if(entry.key=="snapshot"){
            if(value.size()>64)return package_problem(ReadError::invalid_query,requested);
            requested=value;
        }else if(!detail&&entry.key=="cursor")query.cursor=value;
        else if(!detail&&entry.key=="limit"){
            auto result=std::from_chars(value.data(),value.data()+value.size(),query.limit);
            if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||query.limit==0||query.limit>100)
                return package_problem(ReadError::invalid_query,requested);
        }else return package_problem(ReadError::invalid_query,requested);
    }
    if(query.cursor&&requested.empty())return package_problem(ReadError::invalid_query,requested);
    for(unsigned char c:requested)if(c<32||c==127)return package_problem(ReadError::invalid_query,requested);
    auto reader=SqliteSnapshotReader::open(database,channel,requested);
    if(!reader)return package_problem(reader.error(),requested);
    auto page=detail?reader->source_detail(id):history?reader->snapshots(query):reader->sources(query);
    if(!page)return package_problem(page.error(),requested);
    // Only an explicit published source-detail pin has this cache contract.
    // The route and the two encoded identity components cannot collide with
    // current or manifest validators; unpinned and negative results stay no-store.
    if(detail&&!requested.empty()&&page->status==200){
        const cx::http::EntityTag tag{"cx-source-detail-v1-"+opaque_tag(page->id,false)+"-"+opaque_tag(id,false),true};
        return conditional_json(context,tag,page->id,page->json,"private, max-age=0, must-revalidate");
    }
    auto response=json_response(page->json,page->status,page->status==200?"application/json":"application/problem+json");
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

cx::http::Response snapshot_diff_route(const cx::api::RequestContext& context,
                                     const std::filesystem::path& database,const std::string& channel){
    auto id=cx::api::path_parameter<std::string>(context,"snapshotId");
    if(!id||id->empty()||id->size()>64)return package_problem(ReadError::invalid_query,"");
    for(unsigned char c:*id)if(c<32||c==127)return package_problem(ReadError::invalid_query,"");
    SourceQuery query;std::string from;std::set<std::string> seen;
    for(const auto& entry:context.query().entries()){
        if(!entry.value||entry.value->empty()||!seen.insert(entry.key).second)return package_problem(ReadError::invalid_query,*id);
        const auto& value=*entry.value;
        if(entry.key=="from"){
            if(value.size()>64)return package_problem(ReadError::invalid_query,*id);
            from=value;
        }else if(entry.key=="cursor")query.cursor=value;
        else if(entry.key=="limit"){
            auto p=std::from_chars(value.data(),value.data()+value.size(),query.limit);
            if(p.ec!=std::errc{}||p.ptr!=value.data()+value.size()||query.limit==0||query.limit>100)
                return package_problem(ReadError::invalid_query,*id);
        }else return package_problem(ReadError::invalid_query,*id);
    }
    if(from.empty())return package_problem(ReadError::invalid_query,*id);
    for(unsigned char c:from)if(c<32||c==127)return package_problem(ReadError::invalid_query,*id);
    auto reader=SqliteSnapshotReader::open(database,channel,*id);
    if(!reader)return package_problem(reader.error(),*id);
    auto page=reader->snapshot_diff(from,query);
    if(!page)return package_problem(page.error(),*id);
    auto response=json_response(page->json);
    (void)response.headers.set("Cache-Control","no-store");
    return response;
}

}
std::expected<void,cx::api::AppError> add_local_catalog_read_routes(cx::api::App& app,std::filesystem::path root) {
    for(bool current:{true,false}) {
        cx::api::RouteSpec route;
        route.path=current?"/api/v1/snapshots/current":"/api/v1/snapshots/{snapshotId}/manifest";
        route.operation_id=current?"getCurrentSnapshot":"getSnapshotManifest";
        route.summary=current?"Current local publication":"Pinned local publication manifest";
        // Full static P0 contract is separate; this partial local executable
        // deliberately does not expose unimplemented OpenAPI operations.
        route.include_in_schema=false;
        ReadFn reader=[root,current](const std::string& id)->std::expected<ReadReply,ReadError>{
            const auto local=read_local_publication_snapshot(root,id);
            if(!local)return std::unexpected(local.error());
            return ReadReply{local->id,current?local->current_json:local->manifest_json};
        };
        auto registered=app.add(std::move(route),[reader=std::move(reader),current](const cx::api::RequestContext& context){
            return read_route(context,reader,current);
        });
        if(!registered)return registered;
    }
    return {};
}

std::expected<void,cx::api::AppError> add_sqlite_catalog_current_route(
    cx::api::App& app,std::filesystem::path database,std::string channel){
    // Current and package page routes; database publication.manifest is not
    // necessarily an actual observation-shard manifest with proven member IDs.
    cx::api::RouteSpec route;
    route.path="/api/v1/snapshots/current";route.operation_id="getCurrentSnapshot";
    route.summary="Current canonical SQLite publication";
    route.include_in_schema=false;
    ReadFn reader=[database,channel](const std::string& id)
        -> std::expected<ReadReply,ReadError>{
        auto transaction=SqliteSnapshotReader::open(database,channel,id);
        if(!transaction)return std::unexpected(transaction.error());
        auto response=transaction->read();
        if(!response)return std::unexpected(response.error());
        return ReadReply{std::move(response->id),std::move(response->current_json)};
    };
    auto current=app.add(std::move(route),[reader=std::move(reader)](const cx::api::RequestContext& context){
        return read_route(context,reader,true);
    });
    if(!current)return current;
    cx::api::RouteSpec search;search.path="/api/v1/packages";search.operation_id="searchPackages";
    search.summary="Pinned canonical SQLite active package summaries";search.include_in_schema=false;
    auto pages=app.add(std::move(search),[database,channel](const cx::api::RequestContext& context){
        return packages_route(context,database,channel);
    });
    if(!pages)return pages;
    cx::api::RouteSpec suggest;suggest.path="/api/v1/suggestions";suggest.operation_id="getSuggestions";
    suggest.summary="Bounded observed record name prefixes";suggest.include_in_schema=false;
    auto suggestions=app.add(std::move(suggest),[database,channel](const cx::api::RequestContext& context){
        return packages_route(context,database,channel,true);
    });
    if(!suggestions)return suggestions;
    cx::api::RouteSpec detail;detail.path="/api/v1/packages/{packageId}";detail.operation_id="getPackage";
    detail.summary="Exact pinned canonical SQLite package metadata";detail.include_in_schema=false;
    detail.parameters.push_back({"packageId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque source-qualified package ID"});
    auto package=app.add(std::move(detail),[database,channel](const cx::api::RequestContext& context){
        return package_detail_route(context,database,channel);
    });
    if(!package)return package;
    cx::api::RouteSpec versions;versions.path="/api/v1/packages/{packageId}/versions";versions.operation_id="listVersions";
    versions.summary="Pinned observed metadata-only release records";versions.include_in_schema=false;
    versions.parameters.push_back({"packageId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque source-qualified package ID"});
    auto release_pages=app.add(std::move(versions),[database,channel](const cx::api::RequestContext& context){
        return release_page_route(context,database,channel);
    });
    if(!release_pages)return release_pages;
    cx::api::RouteSpec release;release.path="/api/v1/releases/{releaseId}";release.operation_id="getRelease";
    release.summary="Exact pinned observed metadata-only release";release.include_in_schema=false;
    release.parameters.push_back({"releaseId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque native stable release ID"});
    auto release_detail=app.add(std::move(release),[database,channel](const cx::api::RequestContext& context){
        return release_detail_route(context,database,channel);
    });
    if(!release_detail)return release_detail;
    cx::api::RouteSpec dependencies;dependencies.path="/api/v1/releases/{releaseId}/dependencies";dependencies.operation_id="listDependencies";
    dependencies.summary="Pinned direct recorded dependency observations";dependencies.include_in_schema=false;
    dependencies.parameters.push_back({"releaseId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque native stable release ID"});
    auto direct=app.add(std::move(dependencies),[database,channel](const cx::api::RequestContext& context){
        return dependency_page_route(context,database,channel);
    });
    if(!direct)return direct;
    cx::api::RouteSpec dependents;dependents.path="/api/v1/packages/{packageId}/dependents";dependents.operation_id="listDependents";
    dependents.summary="Pinned explicit source-bound dependent observations";dependents.include_in_schema=false;
    dependents.parameters.push_back({"packageId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque source-qualified package ID"});
    auto reverse=app.add(std::move(dependents),[database,channel](const cx::api::RequestContext& context){
        return dependency_page_route(context,database,channel,true);
    });
    if(!reverse)return reverse;
    cx::api::RouteSpec sources;sources.path="/api/v1/sources";sources.operation_id="listSources";
    sources.summary="Pinned declared source scopes and coverage";sources.include_in_schema=false;
    auto scopes=app.add(std::move(sources),[database,channel](const cx::api::RequestContext& context){
        return source_route(context,database,channel,false);
    });
    if(!scopes)return scopes;
    cx::api::RouteSpec source;source.path="/api/v1/sources/{sourceId}";source.operation_id="getSource";
    source.summary="Exact pinned source scope and checkpoint";source.include_in_schema=false;
    source.parameters.push_back({"sourceId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque source-qualified scope ID"});
    auto source_detail=app.add(std::move(source),[database,channel](const cx::api::RequestContext& context){
        return source_route(context,database,channel,true);
    });
    if(!source_detail)return source_detail;
    cx::api::RouteSpec snapshots;snapshots.path="/api/v1/snapshots";snapshots.operation_id="listSnapshots";
    snapshots.summary="Published predecessor history pinned to selected snapshot";snapshots.include_in_schema=false;
    auto history=app.add(std::move(snapshots),[database,channel](const cx::api::RequestContext& context){
        return source_route(context,database,channel,false,true);
    });
    if(!history)return history;
    cx::api::RouteSpec diff;diff.path="/api/v1/snapshots/{snapshotId}/diff";diff.operation_id="getSnapshotDiff";
    diff.summary="Exact direct predecessor recorded publication events";diff.include_in_schema=false;
    diff.parameters.push_back({"snapshotId",cx::api::ParameterLocation::path,true,cx::json::object{{"type","string"}},"Opaque published snapshot ID"});
    return app.add(std::move(diff),[database=std::move(database),channel=std::move(channel)](const cx::api::RequestContext& context){
        return snapshot_diff_route(context,database,channel);
    });
}
}
