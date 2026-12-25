// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_sqlite_data.hpp"
#include <sqlite3.h>
#include <nlohmann/json.hpp>
#include <map>
#include <array>
#include <set>
#include <tuple>
#include <cstring>
#include <stdexcept>
#include <optional>
#include <cstdint>
#include <string_view>

namespace cx_index_local {
namespace {
using Json=nlohmann::json;
struct CloseDb{void operator()(sqlite3* db)const noexcept{if(db)sqlite3_close_v2(db);}};
struct Finalize{void operator()(sqlite3_stmt* stmt)const noexcept{if(stmt)sqlite3_finalize(stmt);}};
using Db=std::unique_ptr<sqlite3,CloseDb>;
using Statement=std::unique_ptr<sqlite3_stmt,Finalize>;
struct Failure{ReadError error;};
[[noreturn]] void fail(ReadError error){throw Failure{error};}
[[noreturn]] void sql_failure(int result) {
    switch(result&0xff){
    case SQLITE_BUSY:case SQLITE_LOCKED:fail(ReadError::database_busy);
    case SQLITE_CORRUPT:case SQLITE_NOTADB:case SQLITE_SCHEMA:case SQLITE_ERROR:
        fail(ReadError::invalid_database);
    default:fail(ReadError::publication_unavailable);
    }
}
void require_ok(int result){if(result!=SQLITE_OK)sql_failure(result);}
void exec(sqlite3* db,const char* sql){require_ok(sqlite3_exec(db,sql,nullptr,nullptr,nullptr));}
Statement prepare(sqlite3* db,const char* sql){
    sqlite3_stmt* raw=nullptr;const int result=sqlite3_prepare_v2(db,sql,-1,&raw,nullptr);
    Statement stmt(raw);require_ok(result);return stmt;
}
void bind_text(Statement& stmt,int field,const std::string& value){
    require_ok(sqlite3_bind_text(stmt.get(),field,value.data(),static_cast<int>(value.size()),SQLITE_TRANSIENT));
}
int step(Statement& stmt){
    const int rc=sqlite3_step(stmt.get());if(rc!=SQLITE_ROW&&rc!=SQLITE_DONE)sql_failure(rc);return rc;
}
std::string text(Statement& stmt,int field,std::size_t maximum=2048){
    if(sqlite3_column_type(stmt.get(),field)!=SQLITE_TEXT)fail(ReadError::invalid_database);
    const auto n=sqlite3_column_bytes(stmt.get(),field);
    const auto* p=sqlite3_column_text(stmt.get(),field);
    if(!p||n<0||static_cast<std::size_t>(n)>maximum)fail(ReadError::invalid_database);
    return std::string(reinterpret_cast<const char*>(p),static_cast<std::size_t>(n));
}
bool valid_id(const std::string& value,std::size_t maximum){
    if(value.empty()||value.size()>maximum)return false;
    for(unsigned char c:value)if(c<32||c==127)return false;
    return true;
}
std::string source_id(const std::string& provider,const std::string& registry,const std::string& scope){
    // Canonical source tuple, encoded reversibly. No internal DB row IDs or
    // guessed equivalence. Distinct fields remain distinct, no content digest.
    std::string result="scope-v1";
    constexpr char digits[]="0123456789abcdef";
    for(const auto* field:{&provider,&registry,&scope}){
        result+=':';
        for(unsigned char c:*field){result+=digits[c>>4];result+=digits[c&15];}
    }
    if(result.size()>512)fail(ReadError::invalid_database);
    return result;
}
bool known_state(const std::string& state){
    return state=="complete"||state=="partial"||state=="blocked"||state=="failed"||state=="unknown";
}
Json boundary_value(const Json& boundary,const char* key){
    if(boundary.is_object()&&boundary.contains(key)&&boundary.at(key).is_string()){
        const auto& value=boundary.at(key).get_ref<const std::string&>();
        if(!value.empty()&&value.size()<=1024)return value;
    }
    return nullptr;
}
Json coverage(sqlite3* db,const std::string& snapshot){
    auto stmt=prepare(db,R"SQL(SELECT r.provider_id,r.registry_key,s.scope_key,
         c.dimension,c.status,c.boundary,c.observed_count
         FROM snapshot_scope s JOIN registry r ON r.id=s.registry_id
         LEFT JOIN coverage c ON c.checkpoint_id=s.checkpoint_id
         WHERE s.snapshot_id=? ORDER BY r.provider_id,r.registry_key,s.scope_key,c.dimension
         LIMIT 769)SQL");
    bind_text(stmt,1,snapshot);
    struct Scope{
        Json row;
        std::map<std::string,std::pair<Json,Json>> dimensions;
    };
    std::map<std::tuple<std::string,std::string,std::string>,Scope> scopes;
    std::size_t count=0;
    std::optional<std::string> common_status;
    bool same=true;
    while(step(stmt)==SQLITE_ROW){
        if(++count>768)fail(ReadError::invalid_database); // bounded wire source limit
        const auto provider=text(stmt,0,64),registry=text(stmt,1,64),scope=text(stmt,2,256);
        const auto dimension=text(stmt,3,16),status=text(stmt,4,16);
        auto boundary=Json::parse(text(stmt,5,65536),nullptr,false);
        if(provider.empty()||registry.empty()||scope.empty()||!known_state(status)||
           (dimension!="current"&&dimension!="history"&&dimension!="target")||
           !boundary.is_object()||sqlite3_column_type(stmt.get(),6)!=SQLITE_INTEGER||
           sqlite3_column_int64(stmt.get(),6)<0)fail(ReadError::invalid_database);
        auto& group=scopes[{provider,registry,scope}];
        if(group.row.is_null())group.row={{"sourceId",source_id(provider,registry,scope)},
            {"provider",provider},{"registry",registry},{"current","unknown"},{"history","unknown"},{"target","unknown"},
            {"requestedScope",nullptr},{"actualScope",nullptr},{"observedRecordCount",nullptr}};
        if(!group.dimensions.emplace(dimension,std::pair{
                boundary_value(boundary,"requestedScope"),boundary_value(boundary,"actualScope")}).second)
            fail(ReadError::invalid_database);
        group.row[dimension]=status;
        if(!common_status)common_status=status;else same&=(*common_status==status);
    }
    if(scopes.empty()||scopes.size()>256)fail(ReadError::invalid_database);
    Json sources=Json::array();
    for(auto& [key,group]:scopes){
        (void)key;
        if(group.dimensions.size()!=3)fail(ReadError::invalid_database);
        const auto& first=group.dimensions.begin()->second;
        bool requested_same=true,actual_same=true;
        for(const auto& [dimension,values]:group.dimensions){
            (void)dimension;
            requested_same&=(values.first==first.first);actual_same&=(values.second==first.second);
        }
        if(requested_same)group.row["requestedScope"]=first.first;
        if(actual_same)group.row["actualScope"]=first.second;
        // Per-dimension observed_count is not one deduplicated scope total.
        sources.push_back(std::move(group.row));
    }
    return {{"scopeBasis","declared-sources-only"},
            {"status",same&&common_status?*common_status:"unknown"},{"sources",std::move(sources)}};
}
}
struct SqliteSnapshotReader::Impl {
    Db db;
    std::string id,published_at,channel_head;
    bool active=false,explicit_snapshot=false;
    ~Impl(){if(active&&db)sqlite3_exec(db.get(),"ROLLBACK",nullptr,nullptr,nullptr);}
};
SqliteSnapshotReader::SqliteSnapshotReader(std::unique_ptr<Impl> impl):impl_(std::move(impl)){}
SqliteSnapshotReader::SqliteSnapshotReader(SqliteSnapshotReader&&) noexcept=default;
SqliteSnapshotReader& SqliteSnapshotReader::operator=(SqliteSnapshotReader&&) noexcept=default;
SqliteSnapshotReader::~SqliteSnapshotReader()=default;
std::expected<SqliteSnapshotReader,ReadError> SqliteSnapshotReader::open(
    const std::filesystem::path& database,const std::string& channel,const std::string& requested){
    try{
        if(database.empty()||!valid_id(channel,128)||(!requested.empty()&&!valid_id(requested,64)))
            fail(ReadError::publication_unavailable);
        auto impl=std::make_unique<Impl>();
        const auto encoded=database.u8string();
        std::string name(reinterpret_cast<const char*>(encoded.data()),encoded.size());
        if(name.find('\0')!=std::string::npos)fail(ReadError::publication_unavailable);
        sqlite3* raw=nullptr;
        const int rc=sqlite3_open_v2(name.c_str(),&raw,SQLITE_OPEN_READONLY,nullptr);
        impl->db.reset(raw);require_ok(rc);
        auto* db=impl->db.get();
        if(!db||sqlite3_db_readonly(db,"main")!=1)fail(ReadError::publication_unavailable);
        require_ok(sqlite3_busy_timeout(db,2000));
        exec(db,"PRAGMA query_only=ON");
        exec(db,"BEGIN");impl->active=true;
        // Schema identity is a required reader capability, not a hash or
        // an unrelated validation. Reading it establishes the read snapshot.
        auto version=prepare(db,"SELECT format,migration FROM schema_version WHERE singleton=1");
        if(step(version)!=SQLITE_ROW||text(version,0)!="cx-index-db/1"||
           sqlite3_column_type(version.get(),1)!=SQLITE_INTEGER||
           sqlite3_column_int(version.get(),1)<2||sqlite3_column_int(version.get(),1)>4)
            fail(ReadError::invalid_database);
        if(step(version)!=SQLITE_DONE)fail(ReadError::invalid_database);
        auto active=prepare(db,"SELECT active_snapshot FROM publication_channel WHERE channel=?");
        bind_text(active,1,channel);
        if(step(active)!=SQLITE_ROW||sqlite3_column_type(active.get(),0)==SQLITE_NULL)
            fail(ReadError::publication_unavailable);
        const auto active_id=text(active,0,64);
        if(!valid_id(active_id,64)||step(active)!=SQLITE_DONE)fail(ReadError::invalid_database);
        impl->channel_head=active_id;
        impl->explicit_snapshot=!requested.empty();
        impl->id=requested.empty()?active_id:requested;
        auto selected=prepare(db,R"SQL(SELECT p.published_at,s.published_at
             FROM publication p JOIN snapshot s ON s.id=p.snapshot_id
             WHERE p.snapshot_id=? AND s.state='published')SQL");
        bind_text(selected,1,impl->id);
        if(step(selected)!=SQLITE_ROW)fail(requested.empty()?ReadError::invalid_database:ReadError::snapshot_not_found);
        impl->published_at=text(selected,0,64);
        if(impl->published_at!=text(selected,1,64)||step(selected)!=SQLITE_DONE)
            fail(ReadError::invalid_database);
        // Actual trusted publisher generates UTC RFC3339 via strftime.
        // Require its emitted spelling rather than infer or synthesize a stamp.
        if(impl->published_at.size()<20||impl->published_at[10]!='T'||impl->published_at.back()!='Z')
            fail(ReadError::invalid_database);
        return SqliteSnapshotReader(std::move(impl));
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}
std::expected<SqliteSnapshot,ReadError> SqliteSnapshotReader::read() const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        auto recorded=coverage(impl_->db.get(),impl_->id);
        Json response={{"format","cx-catalog-http/1"},{"kind","current-snapshot"},{"snapshotId",impl_->id},
            {"coverage",recorded},{"warnings",Json::array()},
            {"item",{{"snapshotId",impl_->id},{"coverage",recorded},{"publishedAt",impl_->published_at}}}};
        return SqliteSnapshot{impl_->id,response.dump()};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
// All observed rows belonging to one canonical package remain grouped even
// when only one description matches the query. Mixed descriptions are unknown.
// search_record contains history; the explicit observed filter is essential.
constexpr const char* package_groups=R"SQL(
WITH records AS (
 SELECT p.external_id AS package_id,r.provider_id AS provider,r.registry_key AS registry,
        p.canonical_name AS name,sr.description AS description,c.status AS current_coverage,
        CASE WHEN ?2='' OR lower(p.canonical_name)=lower(?2) THEN 0
             WHEN substr(lower(p.canonical_name),1,length(?2))=lower(?2) THEN 1
             WHEN instr(lower(p.canonical_name),lower(?2))>0 THEN 2
             WHEN instr(lower(sr.description),lower(?2))>0 THEN 3 ELSE 4 END AS match_rank
 FROM search_record sr
 JOIN snapshot_record member ON member.snapshot_id=sr.snapshot_id
    AND member.stable_id=sr.stable_id AND member.scope_key=sr.scope_key
 JOIN record_identity ri ON ri.stable_id=member.stable_id
 JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
 JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=p.registry_id
 JOIN snapshot_scope scope ON scope.snapshot_id=member.snapshot_id
    AND scope.registry_id=member.registry_id AND scope.scope_key=member.scope_key
 JOIN coverage c ON c.checkpoint_id=scope.checkpoint_id AND c.dimension='current'
 WHERE sr.snapshot_id=?1 AND sr.availability='observed' AND member.availability='observed'
    AND (?3='' OR r.provider_id=?3 COLLATE BINARY)
    AND (?4='' OR r.registry_key=?4 COLLATE BINARY)
    AND (?5='' OR p.canonical_name=?5 COLLATE BINARY)
), grouped AS (
 SELECT package_id,provider,registry,name,
   CASE WHEN min(description)=max(description) AND min(description)<>'' THEN min(description) END AS description,
   CASE WHEN min(current_coverage)=max(current_coverage) THEN min(current_coverage) ELSE 'unknown' END AS coverage,
   min(match_rank) AS match_rank
 FROM records GROUP BY package_id,provider,registry,name
), ranked AS (
 SELECT *,CASE WHEN ?6='relevance' THEN match_rank ELSE 0 END AS rank,
       CASE WHEN ?6='provider' THEN provider ELSE name END AS key1,
       CASE WHEN ?6='provider' THEN registry ELSE provider END AS key2,
       CASE WHEN ?6='provider' THEN name ELSE registry END AS key3
 FROM grouped WHERE match_rank<4
)
)SQL";
void bind_query(Statement& stmt,const std::string& snapshot,const PackageQuery& q){
    bind_text(stmt,1,snapshot);bind_text(stmt,2,q.query);bind_text(stmt,3,q.provider);
    bind_text(stmt,4,q.registry);bind_text(stmt,5,q.name);bind_text(stmt,6,q.sort);
}
Json query_identity(const PackageQuery& q){
    return {{"q",q.query},{"p",q.provider},{"r",q.registry},{"n",q.name},{"o",q.sort},{"l",q.limit}};
}
std::string cursor_token(const std::string& snapshot,const PackageQuery& q,const std::string& last){
    const auto text=Json{{"s",snapshot},{"f",query_identity(q)},{"k",last}}.dump();
    std::string result="cp1:";constexpr char digits[]="0123456789abcdef";
    for(unsigned char c:text){result+=digits[c>>4];result+=digits[c&15];}
    if(result.size()>2048)fail(ReadError::unsupported_query);
    return result;
}
int nibble(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;}
std::string decode_cursor(const std::string& token,const std::string& snapshot,const PackageQuery& q){
    if(token.size()>2048||!token.starts_with("cp1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto value=Json::parse(raw,nullptr,false);
    if(!value.is_object()||value.size()!=3||!value.contains("s")||!value.contains("f")||
       !value.contains("k")||!value.at("s").is_string()||!value.at("f").is_object()||!value.at("k").is_string())
        fail(ReadError::invalid_query);
    if(value.at("s")!=snapshot||value.at("f")!=query_identity(q))fail(ReadError::cursor_conflict);
    const auto key=value.at("k").get<std::string>();
    if(!valid_id(key,512))fail(ReadError::invalid_query);
    return key;
}
struct Key{int rank=0;std::string key1,key2,key3,package;};
Key key_at(Statement& stmt,int start){
    if(sqlite3_column_type(stmt.get(),start)!=SQLITE_INTEGER)fail(ReadError::invalid_database);
    return {sqlite3_column_int(stmt.get(),start),text(stmt,start+1,256),text(stmt,start+2,256),
            text(stmt,start+3,256),text(stmt,start+4,512)};
}
bool valid_filter(const std::string& value,std::size_t max){
    // Empty means no exact filter; API rejects explicit empty exact filters.
    return value.empty()||valid_id(value,max);
}
}
std::expected<SqlitePackagePage,ReadError> SqliteSnapshotReader::suggestions(const PackageQuery& q) const{
    try {
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!q.limit||q.limit>100||!valid_filter(q.query,512)||!valid_filter(q.provider,64)||
           !valid_filter(q.registry,64)||q.cursor||!q.name.empty()||q.sort!="relevance")fail(ReadError::invalid_query);
        auto* db=impl_->db.get();
        auto stmt=prepare(db,R"SQL(
          SELECT DISTINCT p.external_id,m.stable_id,r.provider_id,r.registry_key,p.canonical_name,
                 CASE WHEN lower(p.canonical_name)=lower(?2) THEN 0 ELSE 1 END AS rank
          FROM snapshot_record m
          JOIN record_identity ri ON ri.stable_id=m.stable_id JOIN revision rv ON rv.id=ri.revision_id
          JOIN version v ON v.id=rv.version_id JOIN package p ON p.id=v.package_id
          JOIN registry r ON r.id=p.registry_id
          WHERE m.snapshot_id=?1 AND m.availability='observed'
            AND (?2='' OR instr(lower(p.canonical_name),lower(?2))=1)
            AND (?3='' OR r.provider_id=?3 COLLATE BINARY) AND (?4='' OR r.registry_key=?4 COLLATE BINARY)
          ORDER BY rank,p.canonical_name COLLATE BINARY,r.provider_id COLLATE BINARY,r.registry_key COLLATE BINARY,
                   p.external_id COLLATE BINARY,m.stable_id COLLATE BINARY LIMIT ?5)SQL");
        bind_text(stmt,1,impl_->id); bind_text(stmt,2,q.query); bind_text(stmt,3,q.provider); bind_text(stmt,4,q.registry);
        require_ok(sqlite3_bind_int(stmt.get(),5,static_cast<int>(q.limit)));
        Json items=Json::array();
        while(step(stmt)==SQLITE_ROW) {
            const auto id=text(stmt,0,512), native=text(stmt,1,512), provider=text(stmt,2,64),
                       registry=text(stmt,3,64), name=text(stmt,4,256);
            if(!valid_id(id,512)||!valid_id(native,512)||!valid_id(name,256)||
               !valid_id(provider,64)||!valid_id(registry,64))fail(ReadError::invalid_database);
            items.push_back({{"packageId",id},{"nativeId",native},{"label",name},
                             {"coordinate",{{"provider",provider},{"registry",registry},{"name",name}}}});
        }
        Json out={{"format","cx-catalog-http/1"},{"kind","suggestion-result"},{"snapshotId",impl_->id},
                  {"coverage",coverage(db,impl_->id)},{"warnings",Json::array()},{"items",std::move(items)},{"limit",q.limit}};
        return SqlitePackagePage{impl_->id,out.dump()};
    } catch(const Failure& e){return std::unexpected(e.error);}
      catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}
std::expected<SqlitePackagePage,ReadError> SqliteSnapshotReader::packages(const PackageQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(q.limit==0||q.limit>100||!valid_filter(q.query,512)||!valid_filter(q.provider,64)||
           !valid_filter(q.registry,64)||!valid_filter(q.name,256)||
           (q.sort!="name"&&q.sort!="provider"&&q.sort!="relevance"))fail(ReadError::invalid_query);
        auto* db=impl_->db.get();std::optional<Key> anchor;
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            const auto last=decode_cursor(*q.cursor,impl_->id,q);
            std::string sql=std::string(package_groups)+"SELECT rank,key1,key2,key3,package_id FROM ranked WHERE package_id=?7";
            auto stmt=prepare(db,sql.c_str());bind_query(stmt,impl_->id,q);bind_text(stmt,7,last);
            if(step(stmt)!=SQLITE_ROW)fail(ReadError::cursor_conflict);
            anchor=key_at(stmt,0);
            if(step(stmt)!=SQLITE_DONE)fail(ReadError::invalid_database);
        }
        std::string sql=std::string(package_groups)+R"SQL(
        SELECT package_id,provider,registry,name,description,coverage
        FROM ranked WHERE (?7=0 OR (rank,key1,key2,key3,package_id)>(?8,?9,?10,?11,?12))
        ORDER BY rank,key1 COLLATE BINARY,key2 COLLATE BINARY,key3 COLLATE BINARY,package_id COLLATE BINARY
        LIMIT ?13)SQL";
        auto stmt=prepare(db,sql.c_str());bind_query(stmt,impl_->id,q);
        require_ok(sqlite3_bind_int(stmt.get(),7,anchor?1:0));
        require_ok(sqlite3_bind_int(stmt.get(),8,anchor?anchor->rank:0));
        bind_text(stmt,9,anchor?anchor->key1:"");bind_text(stmt,10,anchor?anchor->key2:"");
        bind_text(stmt,11,anchor?anchor->key3:"");bind_text(stmt,12,anchor?anchor->package:"");
        require_ok(sqlite3_bind_int(stmt.get(),13,static_cast<int>(q.limit+1)));
        Json items=Json::array();bool more=false;std::string last;
        while(step(stmt)==SQLITE_ROW){
            if(items.size()==q.limit){more=true;break;}
            const auto id=text(stmt,0,512),provider=text(stmt,1,64),registry=text(stmt,2,64),name=text(stmt,3,256);
            const auto state=text(stmt,5,16);
            if(!valid_id(id,512)||!valid_id(provider,64)||!valid_id(registry,64)||
               !valid_id(name,256)||!known_state(state))fail(ReadError::invalid_database);
            Json description=nullptr;
            // Do not truncate a supplied long description or expose a partial
            // one; compact summary can leave it unknown.
            if(sqlite3_column_type(stmt.get(),4)==SQLITE_TEXT&&sqlite3_column_bytes(stmt.get(),4)<=2048)
                description=text(stmt,4,2048);
            items.push_back({{"packageId",id},{"coordinate",{{"provider",provider},{"registry",registry},{"name",name}}},
                             {"description",description},{"coverage",state}});
            last=id;
        }
        Json next=more?Json(cursor_token(impl_->id,q,last)):Json(nullptr);
        Json response={{"format","cx-catalog-http/1"},{"kind","package-page"},{"snapshotId",impl_->id},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array()},
            {"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",next}}}};
        return SqlitePackagePage{impl_->id,response.dump()};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::package_detail(const std::string& id) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(id,512))fail(ReadError::invalid_query);
        auto* db=impl_->db.get();
        std::string sql=std::string(package_groups)+
            "SELECT package_id,provider,registry,name,description,coverage FROM ranked WHERE package_id=?7 COLLATE BINARY";
        auto stmt=prepare(db,sql.c_str());bind_query(stmt,impl_->id,PackageQuery{});bind_text(stmt,7,id);
        const auto recorded=coverage(db,impl_->id);
        if(step(stmt)==SQLITE_ROW){
            const auto provider=text(stmt,1,64),registry=text(stmt,2,64),name=text(stmt,3,256);
            const auto state=text(stmt,5,16);
            if(text(stmt,0,512)!=id||!valid_id(provider,64)||!valid_id(registry,64)||
               !valid_id(name,256)||!known_state(state))fail(ReadError::invalid_database);
            Json description=nullptr;
            if(sqlite3_column_type(stmt.get(),4)==SQLITE_TEXT&&sqlite3_column_bytes(stmt.get(),4)<=2048)
                description=text(stmt,4,2048);
            if(step(stmt)!=SQLITE_DONE)fail(ReadError::invalid_database);
            Json item={{"packageId",id},{"coordinate",{{"provider",provider},{"registry",registry},{"name",name}}},
                       {"description",description},{"coverage",state}};
            return SqlitePackageDetail{impl_->id,Json{{"format","cx-catalog-http/1"},{"kind","package-detail"},
                  {"snapshotId",impl_->id},{"coverage",recorded},{"warnings",Json::array()},{"item",item}}.dump(),200};
        }
        // Only exact retained membership with a complete current scan of
        // every represented scope for its registry supports current-view
        // absence. It does not prove upstream removal/withdrawal.
        auto known=prepare(db,R"SQL(
          SELECT count(*),sum(CASE WHEN c.status='complete' THEN 0 ELSE 1 END)
          FROM snapshot_record member JOIN record_identity ri ON ri.stable_id=member.stable_id
          JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
          JOIN package p ON p.id=v.package_id
          JOIN snapshot_scope sc ON sc.snapshot_id=member.snapshot_id AND sc.registry_id=member.registry_id
          LEFT JOIN coverage c ON c.checkpoint_id=sc.checkpoint_id AND c.dimension='current'
          WHERE member.snapshot_id=?1 AND p.external_id=?2 COLLATE BINARY
        )SQL");
        bind_text(known,1,impl_->id);bind_text(known,2,id);
        if(step(known)!=SQLITE_ROW)fail(ReadError::invalid_database);
        const bool absent=sqlite3_column_int64(known.get(),0)>0&&sqlite3_column_type(known.get(),1)==SQLITE_INTEGER&&sqlite3_column_int64(known.get(),1)==0;
        if(step(known)!=SQLITE_DONE)fail(ReadError::invalid_database);
        const unsigned status=absent?404:422;
        const char* code=absent?"package-not-observed":"package-coverage-unknown";
        Json body={{"type",std::string("urn:cx:problem:")+code},{"title",absent?"Not Found":"Unprocessable Content"},
            {"status",status},{"code",code},{"detail",absent?"Package is not observed in the selected known current scope.":"No package observation in the selected scope; absence is not established."},
            {"snapshotId",impl_->id},{"coverage",recorded}};
        return SqlitePackageDetail{impl_->id,body.dump(),status};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
std::string release_cursor(const std::string& snapshot,const std::string& package,const ReleaseQuery& q,const std::string& last){
    const auto raw=Json{{"s",snapshot},{"p",package},{"l",q.limit},{"k",last}}.dump();
    std::string result="cr1:";constexpr char digits[]="0123456789abcdef";
    for(unsigned char c:raw){result+=digits[c>>4];result+=digits[c&15];}
    if(result.size()>2048)fail(ReadError::unsupported_query);
    return result;
}
std::string release_anchor(const std::string& token,const std::string& snapshot,const std::string& package,const ReleaseQuery& q){
    if(token.size()>2048||!token.starts_with("cr1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto value=Json::parse(raw,nullptr,false);
    if(!value.is_object()||value.size()!=4||!value.contains("s")||!value.contains("p")||
       !value.contains("l")||!value.contains("k")||!value.at("s").is_string()||
       !value.at("p").is_string()||!value.at("l").is_number_unsigned()||!value.at("k").is_string())
        fail(ReadError::invalid_query);
    if(value.at("s")!=snapshot||value.at("p")!=package||value.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    auto key=value.at("k").get<std::string>();
    if(!valid_id(key,512))fail(ReadError::invalid_query);
    return key;
}
constexpr const char* active_release_from=R"SQL(
 FROM snapshot_record member JOIN record_identity ri ON ri.stable_id=member.stable_id
 JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
 JOIN package p ON p.id=v.package_id JOIN registry r ON r.id=member.registry_id
 JOIN observation o ON o.id=member.observation_id
 JOIN source_checkpoint cp ON cp.id=o.checkpoint_id
 WHERE member.snapshot_id=?1 AND p.external_id=?2 COLLATE BINARY AND member.availability='observed'
)SQL";
Json present_or_null(const Json& object,const char* field){
    if(object.contains(field))return object.at(field);
    return nullptr;
}
Json project_release(sqlite3* db,const std::string& snapshot,const std::string& package,const std::string& id){
    std::string sql=std::string("SELECT r.provider_id,r.registry_key,p.canonical_name,v.raw_version,v.scheme,o.normalized,member.scope_key,cp.upstream_token,member.capability")+
        active_release_from+" AND member.stable_id=?3 COLLATE BINARY ORDER BY r.provider_id,r.registry_key,member.scope_key LIMIT 101";
    auto rows=prepare(db,sql.c_str());bind_text(rows,1,snapshot);bind_text(rows,2,package);bind_text(rows,3,id);
    Json coordinate=nullptr,yanked=nullptr,provenance=Json::array();
    while(step(rows)==SQLITE_ROW){
        if(text(rows,8,32)!="metadata-only")fail(ReadError::unsupported_query);
        if(provenance.size()==100)fail(ReadError::unsupported_query);
        const auto provider=text(rows,0,64),registry=text(rows,1,64),name=text(rows,2,256);
        const auto version=text(rows,3,256),scheme=text(rows,4,64);
        const auto observation=Json::parse(text(rows,5,1048576),nullptr,false);
        if(!observation.is_object()||!observation.contains("identity")||!observation.at("identity").is_object())
            fail(ReadError::invalid_database);
        const auto& identity=observation.at("identity");
        if(present_or_null(identity,"provider")!=provider||present_or_null(identity,"registry")!=registry||
           present_or_null(identity,"name")!=name||present_or_null(identity,"version")!=version)
            fail(ReadError::invalid_database);
        auto raw_scheme=present_or_null(identity,"versionScheme");
        if(!raw_scheme.is_null()&&raw_scheme!=scheme)fail(ReadError::invalid_database);
        auto variant=present_or_null(identity,"variant");
        if(variant.is_null())variant=Json::object();
        if(!variant.is_object())fail(ReadError::invalid_database);
        auto observed_yanked=Json(nullptr);
        if(observation.contains("observed")&&observation.at("observed").is_object())
            observed_yanked=present_or_null(observation.at("observed"),"yanked");
        if(!observed_yanked.is_null()&&!observed_yanked.is_boolean())fail(ReadError::invalid_database);
        Json next={{"provider",provider},{"registry",registry},{"name",name},{"version",version},
                   {"versionScheme",raw_scheme},{"revision",present_or_null(identity,"revision")},{"variant",variant}};
        if(coordinate.is_null()){coordinate=std::move(next);yanked=observed_yanked;}
        else if(coordinate!=next||yanked!=observed_yanked)fail(ReadError::unsupported_query);
        const auto scope=text(rows,6,256),checkpoint=text(rows,7,1024);
        if(!valid_id(checkpoint,1024))fail(ReadError::invalid_database);
        provenance.push_back({{"sourceId",source_id(provider,registry,scope)},{"checkpoint",checkpoint},{"publicLocator",nullptr}});
    }
    if(provenance.empty())fail(ReadError::invalid_database);
    return Json{{"releaseId",id},{"packageId",package},{"coordinate",coordinate},
           {"capability",{{"kind","metadata-only"},{"metadataOnly",true},{"consumptionAllowed",false}}},
           {"availability","observed"},{"yanked",yanked},{"provenance",provenance}};
}

}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::releases(const std::string& package,const ReleaseQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(package,512)||q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        std::string anchor;
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            anchor=release_anchor(*q.cursor,impl_->id,package,q);
        }
        auto detail=package_detail(package);
        if(!detail)return std::unexpected(detail.error());
        if(detail->status!=200)return detail;
        auto* db=impl_->db.get();
        // This slice only projects metadata-only observations. A different
        // capability is not silently omitted or authorized.
        std::string sql=std::string("SELECT 1")+active_release_from+" AND member.capability<>'metadata-only' LIMIT 1";
        auto supported=prepare(db,sql.c_str());bind_text(supported,1,impl_->id);bind_text(supported,2,package);
        if(step(supported)==SQLITE_ROW)fail(ReadError::unsupported_query);
        if(!anchor.empty()){
            sql=std::string("SELECT 1")+active_release_from+" AND member.stable_id=?3 COLLATE BINARY LIMIT 1";
            auto exact=prepare(db,sql.c_str());bind_text(exact,1,impl_->id);bind_text(exact,2,package);bind_text(exact,3,anchor);
            if(step(exact)!=SQLITE_ROW)fail(ReadError::cursor_conflict);
        }
        sql=std::string("SELECT DISTINCT member.stable_id")+active_release_from+
            " AND member.stable_id>?3 COLLATE BINARY ORDER BY member.stable_id COLLATE BINARY LIMIT ?4";
        auto ids=prepare(db,sql.c_str());bind_text(ids,1,impl_->id);bind_text(ids,2,package);bind_text(ids,3,anchor);
        require_ok(sqlite3_bind_int(ids.get(),4,static_cast<int>(q.limit+1)));
        Json items=Json::array();bool more=false;std::string last;
        while(step(ids)==SQLITE_ROW){
            if(items.size()==q.limit){more=true;break;}
            const auto id=text(ids,0,512);
            if(!valid_id(id,512))fail(ReadError::invalid_database);
            items.push_back(project_release(db,impl_->id,package,id));
            last=id;
        }
        if(items.empty()&&anchor.empty())fail(ReadError::invalid_database);
        Json next=more?Json(release_cursor(impl_->id,package,q,last)):Json(nullptr);
        Json response={{"format","cx-catalog-http/1"},{"kind","release-page"},{"snapshotId",impl_->id},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array()},{"items",std::move(items)},
            {"pagination",{{"limit",q.limit},{"nextCursor",next}}}};
        return SqlitePackageDetail{impl_->id,response.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::release_detail(const std::string& id) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(id,512))fail(ReadError::invalid_query);
        auto* db=impl_->db.get();
        auto exact=prepare(db,R"SQL(
          SELECT DISTINCT p.external_id FROM snapshot_record member
          JOIN record_identity ri ON ri.stable_id=member.stable_id
          JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
          JOIN package p ON p.id=v.package_id
          WHERE member.snapshot_id=?1 AND member.stable_id=?2 COLLATE BINARY AND member.availability='observed'
        )SQL");
        bind_text(exact,1,impl_->id);bind_text(exact,2,id);
        const auto recorded=coverage(db,impl_->id);
        if(step(exact)==SQLITE_ROW){
            const auto package=text(exact,0,512);
            if(!valid_id(package,512)||step(exact)!=SQLITE_DONE)fail(ReadError::invalid_database);
            auto item=project_release(db,impl_->id,package,id);
            return SqlitePackageDetail{impl_->id,Json{{"format","cx-catalog-http/1"},{"kind","release-detail"},
                  {"snapshotId",impl_->id},{"coverage",recorded},{"warnings",Json::array()},{"item",item}}.dump(),200};
        }
        // An exact retained native record is not an active release. Current
        // complete represented registry scope can support absence only here;
        // unknown/partial retained evidence cannot establish absence.
        auto known=prepare(db,R"SQL(
          SELECT count(*),sum(CASE WHEN c.status='complete' THEN 0 ELSE 1 END)
          FROM snapshot_record member
          JOIN snapshot_scope sc ON sc.snapshot_id=member.snapshot_id AND sc.registry_id=member.registry_id
          LEFT JOIN coverage c ON c.checkpoint_id=sc.checkpoint_id AND c.dimension='current'
          WHERE member.snapshot_id=?1 AND member.stable_id=?2 COLLATE BINARY
        )SQL");
        bind_text(known,1,impl_->id);bind_text(known,2,id);
        if(step(known)!=SQLITE_ROW)fail(ReadError::invalid_database);
        const bool absent=sqlite3_column_int64(known.get(),0)>0&&sqlite3_column_type(known.get(),1)==SQLITE_INTEGER&&sqlite3_column_int64(known.get(),1)==0;
        if(step(known)!=SQLITE_DONE)fail(ReadError::invalid_database);
        const unsigned status=absent?404:422;
        const char* code=absent?"release-not-observed":"release-coverage-unknown";
        Json body={{"type",std::string("urn:cx:problem:")+code},{"title",absent?"Not Found":"Unprocessable Content"},
            {"status",status},{"code",code},{"detail",absent?"Release is not observed in the selected known current scope.":"No release observation in the selected scope; absence is not established."},
            {"snapshotId",impl_->id},{"coverage",recorded}};
        return SqlitePackageDetail{impl_->id,body.dump(),status};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
struct DependencyKey { std::string scope; sqlite3_int64 clause=0,member=0; };
std::string hex_text(const std::string& raw){
    std::string hex;constexpr char digits[]="0123456789abcdef";
    for(unsigned char c:raw){hex+=digits[c>>4];hex+=digits[c&15];}return hex;
}
bool supported_role(const std::string& role){
    return role.empty()||role=="build"||role=="host"||role=="target"||role=="run"||role=="test"||role=="optional"||role=="unknown";
}
std::string dependency_cursor(const std::string& snapshot,const std::string& id,const DependencyQuery& q,const DependencyKey& key){
    auto result="cd1:"+hex_text(Json{{"s",snapshot},{"o",id},{"r",q.role},{"l",q.limit},{"k",key.scope},{"c",key.clause},{"m",key.member}}.dump());
    if(result.size()>2048)fail(ReadError::unsupported_query);
    return result;
}
DependencyKey decode_dependency_cursor(const std::string& token,const std::string& snapshot,const std::string& id,const DependencyQuery& q){
    if(token.size()>2048||!token.starts_with("cd1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto v=Json::parse(raw,nullptr,false);
    if(!v.is_object()||v.size()!=7||!v.contains("s")||!v.contains("o")||!v.contains("r")||!v.contains("l")||
       !v.contains("k")||!v.contains("c")||!v.contains("m")||!v.at("s").is_string()||!v.at("o").is_string()||
       !v.at("r").is_string()||!v.at("l").is_number_unsigned()||!v.at("k").is_string()||
       !v.at("c").is_number_unsigned()||!v.at("m").is_number_unsigned())fail(ReadError::invalid_query);
    if(v.at("s")!=snapshot||v.at("o")!=id||v.at("r")!=q.role||v.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    if(v.at("c").get<std::uint64_t>()>INT64_MAX||v.at("m").get<std::uint64_t>()>INT64_MAX)fail(ReadError::invalid_query);
    DependencyKey key{v.at("k").get<std::string>(),v.at("c").get<sqlite3_int64>(),v.at("m").get<sqlite3_int64>()};
    if(!valid_id(key.scope,256))fail(ReadError::invalid_query);
    return key;
}
DependencyKey dependency_key(Statement& stmt,int offset=0){
    if(sqlite3_column_type(stmt.get(),offset+1)!=SQLITE_INTEGER||sqlite3_column_type(stmt.get(),offset+2)!=SQLITE_INTEGER)
        fail(ReadError::invalid_database);
    DependencyKey key{text(stmt,offset,256),sqlite3_column_int64(stmt.get(),offset+1),sqlite3_column_int64(stmt.get(),offset+2)};
    if(!valid_id(key.scope,256)||key.clause<0||key.member<0)fail(ReadError::invalid_database);
    return key;
}
Json json_column(Statement& stmt,int field,bool nullable=false){
    if(nullable&&sqlite3_column_type(stmt.get(),field)==SQLITE_NULL)return nullptr;
    auto value=Json::parse(text(stmt,field,1048576),nullptr,false);
    if(value.is_discarded())fail(ReadError::invalid_database);
    return value;
}
Json nullable_column(Statement& stmt,int field,std::size_t maximum){
    if(sqlite3_column_type(stmt.get(),field)==SQLITE_NULL)return nullptr;
    return text(stmt,field,maximum);
}
Json explicit_text(const Json& coord,const char* field,std::size_t limit,bool required=false){
    if(!coord.contains(field)||coord.at(field).is_null()){
        if(required)fail(ReadError::unsupported_query);
        return nullptr;
    }
    const auto& value=coord.at(field);
    if(!value.is_string()||!valid_id(value.get<std::string>(),limit))fail(ReadError::unsupported_query);
    return value;
}
Json tagged_value(const Json& tagged,std::size_t limit){
    if(!tagged.is_object()||!tagged.contains("state"))fail(ReadError::invalid_database);
    if(tagged.at("state")!="known")return nullptr;
    if(!tagged.contains("value")||!tagged.at("value").is_string()||tagged.at("value").get_ref<const std::string&>().size()>limit)
        fail(ReadError::unsupported_query);
    return tagged.at("value");
}
constexpr const char* dependency_from=R"SQL(
 FROM published_dependency_facts f
 JOIN observation o ON o.id=f.observation_id
 JOIN registry r ON r.id=o.registry_id JOIN source_checkpoint cp ON cp.id=o.checkpoint_id
 LEFT JOIN registry tr ON tr.id=f.target_registry_id
 LEFT JOIN package tp ON tp.id=f.source_target_package_id
 WHERE f.snapshot_id=?1 AND f.stable_id=?2 COLLATE BINARY AND f.availability='observed'
 AND (?3='' OR f.role=?3 COLLATE BINARY)
)SQL";
void bind_dependency(Statement& stmt,const std::string& snapshot,const std::string& id,const DependencyQuery& q){
    bind_text(stmt,1,snapshot);bind_text(stmt,2,id);bind_text(stmt,3,q.role);
}
Json project_dependency(Statement& stmt,const std::string& id,const DependencyKey& key){
    if(text(stmt,23,32)!="metadata-only")fail(ReadError::unsupported_query);
    auto coord=json_column(stmt,11);
    if(!coord.is_object())fail(ReadError::invalid_database);
    const auto provider=text(stmt,20,64),registry=text(stmt,21,64);
    auto sid=source_id(provider,registry,key.scope);
    auto record="dep-v1:"+hex_text(id)+":"+sid+":"+std::to_string(key.clause)+":"+std::to_string(key.member);
    if(record.size()>512)fail(ReadError::unsupported_query);
    const auto role=text(stmt,6,64),state=text(stmt,16,32);
    auto raw_constraint=json_column(stmt,12),raw_condition=json_column(stmt,8);
    Json raw={{"sourceId",sid},{"checkpoint",text(stmt,22,1024)},{"clauseOrdinal",key.clause},{"memberOrdinal",key.member},
        {"ownerFeature",nullable_column(stmt,3,256)},{"ownerComponent",nullable_column(stmt,4,256)},
        {"groupKind",text(stmt,5,16)},{"rawRole",json_column(stmt,7)},{"conditionRaw",raw_condition},
        {"conditionAst",json_column(stmt,9,true)},{"conditionState",text(stmt,10,16)},{"targetCoordinate",coord},
        {"rawConstraint",raw_constraint},{"comparisonScheme",json_column(stmt,13)},{"defaultFeatureState",text(stmt,14,32)},
        {"featureIntent",json_column(stmt,15)},{"sourceTargetState",state},
        {"sourceTargetProvider",nullable_column(stmt,17,64)},{"sourceTargetRegistry",nullable_column(stmt,18,64)},
        {"sourceTargetPackageId",nullable_column(stmt,19,512)}};
    Json unresolved=(state=="unresolved"||state=="ambiguous")?Json(true):Json(nullptr);
    return Json{{"ownerReleaseId",id},{"recordId",record},{"name",explicit_text(coord,"name",256,true)},
        {"provider",explicit_text(coord,"provider",64)},{"registry",explicit_text(coord,"registry",64)},{"role",role},
        {"versionExpression",tagged_value(raw_constraint,1024)},{"condition",tagged_value(raw_condition,1048576)},
        {"unresolved",unresolved},{"raw",raw},{"consumptionAllowed",false}};
}

}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::dependencies(const std::string& id,const DependencyQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(id,512)||q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        if(!supported_role(q.role))fail(ReadError::unsupported_query);
        std::optional<DependencyKey> anchor;
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            anchor=decode_dependency_cursor(*q.cursor,impl_->id,id,q);
        }
        auto owner=release_detail(id);
        if(!owner)return std::unexpected(owner.error());
        if(owner->status!=200)return owner;
        auto* db=impl_->db.get();
        if(anchor){
            auto sql=std::string("SELECT 1")+dependency_from+" AND (f.scope_key,f.clause_ordinal,f.member_ordinal)=(?4,?5,?6)";
            auto exact=prepare(db,sql.c_str());bind_dependency(exact,impl_->id,id,q);bind_text(exact,4,anchor->scope);
            require_ok(sqlite3_bind_int64(exact.get(),5,anchor->clause));require_ok(sqlite3_bind_int64(exact.get(),6,anchor->member));
            if(step(exact)!=SQLITE_ROW)fail(ReadError::cursor_conflict);
            if(step(exact)!=SQLITE_DONE)fail(ReadError::invalid_database);
        }
        auto sql=std::string("SELECT f.scope_key,f.clause_ordinal,f.member_ordinal,f.owner_feature,f.owner_component,f.group_kind,f.role,")
            +"f.raw_role,f.condition_raw,f.condition_ast,f.condition_state,f.target_coordinate,f.raw_constraint,f.comparison_scheme,"
            +"f.default_feature_state,f.feature_intent,f.source_target_state,tr.provider_id,tr.registry_key,tp.external_id,r.provider_id,r.registry_key,cp.upstream_token,f.capability"
            +dependency_from+" AND (?4=0 OR (f.scope_key,f.clause_ordinal,f.member_ordinal)>(?5,?6,?7))"
            +" ORDER BY f.scope_key COLLATE BINARY,f.clause_ordinal,f.member_ordinal LIMIT ?8";
        auto stmt=prepare(db,sql.c_str());bind_dependency(stmt,impl_->id,id,q);
        require_ok(sqlite3_bind_int(stmt.get(),4,anchor?1:0));bind_text(stmt,5,anchor?anchor->scope:"");
        require_ok(sqlite3_bind_int64(stmt.get(),6,anchor?anchor->clause:0));require_ok(sqlite3_bind_int64(stmt.get(),7,anchor?anchor->member:0));
        require_ok(sqlite3_bind_int(stmt.get(),8,static_cast<int>(q.limit+1)));
        Json items=Json::array();bool more=false;DependencyKey last;
        while(step(stmt)==SQLITE_ROW){
            if(items.size()==q.limit){more=true;break;}
            const auto key=dependency_key(stmt);
            items.push_back(project_dependency(stmt,id,key));
            last=key;
        }
        Json next=more?Json(dependency_cursor(impl_->id,id,q,last)):Json(nullptr);
        Json response={{"format","cx-catalog-http/1"},{"kind","dependency-page"},{"snapshotId",impl_->id},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array({{{"code","dependency-coverage-unknown"},{"message","Direct recorded facts only; dependency completeness is not established."}}})},
            {"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",next}}}};
        return SqlitePackageDetail{impl_->id,response.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
struct DependentKey { std::string owner; DependencyKey edge; };
std::string dependent_cursor(const std::string& snapshot,const std::string& package,const DependencyQuery& q,const DependentKey& key){
    auto token="cb1:"+hex_text(Json{{"s",snapshot},{"p",package},{"r",q.role},{"l",q.limit},
        {"o",key.owner},{"k",key.edge.scope},{"c",key.edge.clause},{"m",key.edge.member}}.dump());
    if(token.size()>2048)fail(ReadError::unsupported_query);
    return token;
}
DependentKey decode_dependent_cursor(const std::string& token,const std::string& snapshot,const std::string& package,const DependencyQuery& q){
    if(token.size()>2048||!token.starts_with("cb1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto v=Json::parse(raw,nullptr,false);
    if(!v.is_object()||v.size()!=8||!v.contains("s")||!v.contains("p")||!v.contains("r")||!v.contains("l")||
       !v.contains("o")||!v.contains("k")||!v.contains("c")||!v.contains("m")||!v.at("s").is_string()||
       !v.at("p").is_string()||!v.at("r").is_string()||!v.at("l").is_number_unsigned()||
       !v.at("o").is_string()||!v.at("k").is_string()||!v.at("c").is_number_unsigned()||!v.at("m").is_number_unsigned())
        fail(ReadError::invalid_query);
    if(v.at("s")!=snapshot||v.at("p")!=package||v.at("r")!=q.role||v.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    if(v.at("c").get<std::uint64_t>()>INT64_MAX||v.at("m").get<std::uint64_t>()>INT64_MAX)fail(ReadError::invalid_query);
    DependentKey key{v.at("o").get<std::string>(),{v.at("k").get<std::string>(),v.at("c").get<sqlite3_int64>(),v.at("m").get<sqlite3_int64>()}};
    if(!valid_id(key.owner,512)||!valid_id(key.edge.scope,256))fail(ReadError::invalid_query);
    return key;
}
constexpr const char* dependent_from=R"SQL(
 FROM published_dependency_facts f
 JOIN observation o ON o.id=f.observation_id
 JOIN registry r ON r.id=o.registry_id JOIN source_checkpoint cp ON cp.id=o.checkpoint_id
 JOIN registry tr ON tr.id=f.target_registry_id
 JOIN package tp ON tp.id=f.source_target_package_id AND tp.registry_id=tr.id
 WHERE f.snapshot_id=?1 AND tp.external_id=?2 COLLATE BINARY AND f.source_target_state='explicit-coordinate'
 AND f.availability='observed' AND (?3='' OR f.role=?3 COLLATE BINARY)
)SQL";
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::dependents(const std::string& package,const DependencyQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(package,512)||q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        if(!supported_role(q.role))fail(ReadError::unsupported_query);
        std::optional<DependentKey> anchor;
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            anchor=decode_dependent_cursor(*q.cursor,impl_->id,package,q);
        }
        auto target=package_detail(package);
        if(!target)return std::unexpected(target.error());
        if(target->status!=200)return target;
        auto* db=impl_->db.get();
        if(anchor){
            auto sql=std::string("SELECT 1")+dependent_from+" AND (f.stable_id,f.scope_key,f.clause_ordinal,f.member_ordinal)=(?4,?5,?6,?7)";
            auto exact=prepare(db,sql.c_str());bind_dependency(exact,impl_->id,package,q);
            bind_text(exact,4,anchor->owner);bind_text(exact,5,anchor->edge.scope);
            require_ok(sqlite3_bind_int64(exact.get(),6,anchor->edge.clause));require_ok(sqlite3_bind_int64(exact.get(),7,anchor->edge.member));
            if(step(exact)!=SQLITE_ROW)fail(ReadError::cursor_conflict);
            if(step(exact)!=SQLITE_DONE)fail(ReadError::invalid_database);
        }
        auto sql=std::string("SELECT f.scope_key,f.clause_ordinal,f.member_ordinal,f.owner_feature,f.owner_component,f.group_kind,f.role,")
            +"f.raw_role,f.condition_raw,f.condition_ast,f.condition_state,f.target_coordinate,f.raw_constraint,f.comparison_scheme,"
            +"f.default_feature_state,f.feature_intent,f.source_target_state,tr.provider_id,tr.registry_key,tp.external_id,r.provider_id,r.registry_key,cp.upstream_token,f.capability,f.stable_id"
            +dependent_from+" AND (?4=0 OR (f.stable_id,f.scope_key,f.clause_ordinal,f.member_ordinal)>(?5,?6,?7,?8))"
            +" ORDER BY f.stable_id COLLATE BINARY,f.scope_key COLLATE BINARY,f.clause_ordinal,f.member_ordinal LIMIT ?9";
        auto stmt=prepare(db,sql.c_str());bind_dependency(stmt,impl_->id,package,q);
        require_ok(sqlite3_bind_int(stmt.get(),4,anchor?1:0));bind_text(stmt,5,anchor?anchor->owner:"");bind_text(stmt,6,anchor?anchor->edge.scope:"");
        require_ok(sqlite3_bind_int64(stmt.get(),7,anchor?anchor->edge.clause:0));require_ok(sqlite3_bind_int64(stmt.get(),8,anchor?anchor->edge.member:0));
        require_ok(sqlite3_bind_int(stmt.get(),9,static_cast<int>(q.limit+1)));
        Json items=Json::array();bool more=false;DependentKey last;
        while(step(stmt)==SQLITE_ROW){
            if(items.size()==q.limit){more=true;break;}
            auto owner=text(stmt,24,512);if(!valid_id(owner,512))fail(ReadError::invalid_database);
            auto key=dependency_key(stmt);
            items.push_back(project_dependency(stmt,owner,key));
            last={std::move(owner),std::move(key)};
        }
        Json next=more?Json(dependent_cursor(impl_->id,package,q,last)):Json(nullptr);
        Json response={{"format","cx-catalog-http/1"},{"kind","dependent-page"},{"snapshotId",impl_->id},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array({{{"code","dependency-coverage-unknown"},{"message","Explicit recorded source bindings only; reverse dependency completeness and resolution are not established."}}})},
            {"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",next}}}};
        return SqlitePackageDetail{impl_->id,response.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
struct SourceEntries { Json coverage; std::map<std::string,Json> rows; };
SourceEntries source_entries(sqlite3* db,const std::string& snapshot){
    SourceEntries result{coverage(db,snapshot),{}};
    // Scope identity is original provider/registry/scope tuple; checkpoint
    // is selected by the same pinned snapshot, even if retained unchanged.
    auto stmt=prepare(db,R"SQL(
      SELECT r.provider_id,r.registry_key,sc.scope_key,cp.upstream_token
      FROM snapshot_scope sc JOIN registry r ON r.id=sc.registry_id
      JOIN source_checkpoint cp ON cp.id=sc.checkpoint_id AND cp.registry_id=sc.registry_id AND cp.scope_key=sc.scope_key
      WHERE sc.snapshot_id=? ORDER BY r.provider_id,r.registry_key,sc.scope_key LIMIT 257
    )SQL");
    bind_text(stmt,1,snapshot);
    std::map<std::string,std::string> checkpoints;
    while(step(stmt)==SQLITE_ROW){
        if(checkpoints.size()==256)fail(ReadError::invalid_database);
        auto id=source_id(text(stmt,0,64),text(stmt,1,64),text(stmt,2,256));
        auto token=text(stmt,3,1024);
        if(!valid_id(token,1024)||!checkpoints.emplace(id,token).second)fail(ReadError::invalid_database);
    }
    for(const auto& item:result.coverage.at("sources")){
        const auto id=item.at("sourceId").get<std::string>();
        auto found=checkpoints.find(id);
        if(found==checkpoints.end())fail(ReadError::invalid_database);
        result.rows.emplace(id,Json{{"coverage",item},{"provenance",{{"sourceId",id},{"checkpoint",found->second},{"publicLocator",nullptr}}}});
    }
    if(result.rows.size()!=checkpoints.size())fail(ReadError::invalid_database);
    return result;
}
std::string source_cursor(const std::string& snapshot,const SourceQuery& q,const std::string& last){
    auto token="cs1:"+hex_text(Json{{"s",snapshot},{"l",q.limit},{"k",last}}.dump());
    if(token.size()>2048)fail(ReadError::unsupported_query);
    return token;
}
std::string decode_source_cursor(const std::string& token,const std::string& snapshot,const SourceQuery& q){
    if(token.size()>2048||!token.starts_with("cs1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto v=Json::parse(raw,nullptr,false);
    if(!v.is_object()||v.size()!=3||!v.contains("s")||!v.contains("l")||!v.contains("k")||
       !v.at("s").is_string()||!v.at("l").is_number_unsigned()||!v.at("k").is_string())fail(ReadError::invalid_query);
    if(v.at("s")!=snapshot||v.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    auto key=v.at("k").get<std::string>();if(!valid_id(key,512))fail(ReadError::invalid_query);
    return key;
}
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::sources(const SourceQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        std::string anchor;
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            anchor=decode_source_cursor(*q.cursor,impl_->id,q);
        }
        auto data=source_entries(impl_->db.get(),impl_->id);
        if(!anchor.empty()&&!data.rows.contains(anchor))fail(ReadError::cursor_conflict);
        Json items=Json::array();bool more=false;std::string last;
        // Bounded authoritative scope list shares the already bounded
        // coverage read; stable encoded exact source-ID keyset, no offset.
        for(auto it=data.rows.upper_bound(anchor);it!=data.rows.end();++it){
            if(items.size()==q.limit){more=true;break;}
            items.push_back(it->second);last=it->first;
        }
        Json next=more?Json(source_cursor(impl_->id,q,last)):Json(nullptr);
        Json body={{"format","cx-catalog-http/1"},{"kind","source-page"},{"snapshotId",impl_->id},
            {"coverage",data.coverage},{"warnings",Json::array()},{"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",next}}}};
        return SqlitePackageDetail{impl_->id,body.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::source_detail(const std::string& id) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!valid_id(id,512))fail(ReadError::invalid_query);
        auto data=source_entries(impl_->db.get(),impl_->id);
        auto found=data.rows.find(id);
        if(found==data.rows.end()){
            Json body={{"type","urn:cx:problem:source-not-declared"},{"title","Not Found"},{"status",404},{"code","source-not-declared"},
                {"detail","Source scope is not declared in the selected snapshot. No wider absence is implied."},{"snapshotId",impl_->id},{"coverage",data.coverage}};
            return SqlitePackageDetail{impl_->id,body.dump(),404};
        }
        Json body={{"format","cx-catalog-http/1"},{"kind","source-detail"},{"snapshotId",impl_->id},
            {"coverage",data.coverage},{"warnings",Json::array()},{"item",found->second}};
        return SqlitePackageDetail{impl_->id,body.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
struct PublishedEntry { std::string id,stamp; std::optional<std::string> parent; };
PublishedEntry published_entry(sqlite3* db,const std::string& id){
    auto stmt=prepare(db,R"SQL(
      SELECT s.parent_id,s.published_at,p.published_at FROM snapshot s
      JOIN publication p ON p.snapshot_id=s.id WHERE s.id=? AND s.state='published'
    )SQL");
    bind_text(stmt,1,id);
    if(step(stmt)!=SQLITE_ROW)fail(ReadError::invalid_database);
    PublishedEntry result{id,text(stmt,1,64),{}};
    if(result.stamp!=text(stmt,2,64)||result.stamp.size()<20||result.stamp[10]!='T'||result.stamp.back()!='Z')
        fail(ReadError::invalid_database);
    if(sqlite3_column_type(stmt.get(),0)!=SQLITE_NULL){
        auto parent=text(stmt,0,64);
        if(!valid_id(parent,64)||parent==id)fail(ReadError::invalid_database);
        result.parent=std::move(parent);
    }
    if(step(stmt)!=SQLITE_DONE)fail(ReadError::invalid_database);
    return result;
}
std::string snapshot_cursor(const std::string& pin,const SourceQuery& q,const std::string& last){
    auto token="ch1:"+hex_text(Json{{"s",pin},{"l",q.limit},{"k",last}}.dump());
    if(token.size()>2048)fail(ReadError::unsupported_query);
    return token;
}
std::string decode_snapshot_cursor(const std::string& token,const std::string& pin,const SourceQuery& q){
    if(token.size()>2048||!token.starts_with("ch1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto v=Json::parse(raw,nullptr,false);
    if(!v.is_object()||v.size()!=3||!v.contains("s")||!v.contains("l")||!v.contains("k")||
       !v.at("s").is_string()||!v.at("l").is_number_unsigned()||!v.at("k").is_string())fail(ReadError::invalid_query);
    if(v.at("s")!=pin||v.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    auto key=v.at("k").get<std::string>();if(!valid_id(key,64))fail(ReadError::invalid_query);
    return key;
}
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::snapshots(const SourceQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        auto* db=impl_->db.get();
        // Explicit pins must also belong to this channel's published
        // predecessor chain. The shared reader can select a globally retained
        // snapshot for other routes; history remains channel-scoped.
        if(impl_->id!=impl_->channel_head){
            std::optional<std::string> check=impl_->channel_head;
            std::set<std::string> seen;
            bool member=false;
            while(check){
                if(seen.size()>=4096)fail(ReadError::unsupported_query);
                if(!seen.insert(*check).second)fail(ReadError::invalid_database);
                if(*check==impl_->id){member=true;break;}
                check=published_entry(db,*check).parent;
            }
            if(!member)fail(ReadError::snapshot_not_found);
        }
        std::optional<std::string> next=impl_->id;
        std::set<std::string> visited;
        // The trusted publication predecessor is a stable immutable chain.
        // Cursor membership is checked within that chain, not globally by ID.
        if(q.cursor){
            if(!impl_->explicit_snapshot)fail(ReadError::invalid_query);
            const auto anchor=decode_snapshot_cursor(*q.cursor,impl_->id,q);
            bool found=false;
            while(next){
                if(visited.size()>=4096)fail(ReadError::unsupported_query);
                if(!visited.insert(*next).second)fail(ReadError::invalid_database);
                auto entry=published_entry(db,*next);next=entry.parent;
                if(entry.id==anchor){found=true;break;}
            }
            if(!found)fail(ReadError::cursor_conflict);
        }
        Json items=Json::array();std::string last;
        while(next&&items.size()<q.limit){
            if(visited.size()>=4096)fail(ReadError::unsupported_query);
            if(!visited.insert(*next).second)fail(ReadError::invalid_database);
            auto entry=published_entry(db,*next);
            auto own_coverage=coverage(db,entry.id);
            items.push_back({{"snapshotId",entry.id},{"coverage",own_coverage},{"publishedAt",entry.stamp}});
            last=entry.id;next=entry.parent;
        }
        if(next){
            if(visited.contains(*next))fail(ReadError::invalid_database);
            // Do not emit a cursor to an unsupported or unpublished ancestor.
            if(visited.size()>=4096)fail(ReadError::unsupported_query);
            (void)published_entry(db,*next);
        }
        Json cursor=next?Json(snapshot_cursor(impl_->id,q,last)):Json(nullptr);
        Json body={{"format","cx-catalog-http/1"},{"kind","snapshot-page"},{"snapshotId",impl_->id},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array()},{"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",cursor}}}};
        return SqlitePackageDetail{impl_->id,body.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

namespace {
using DiffKey=std::array<std::string,5>;
bool history_member(sqlite3* db,const std::string& head,const std::string& id){
    std::optional<std::string> next=head;std::set<std::string> seen;
    while(next){
        if(seen.size()>=4096)fail(ReadError::unsupported_query);
        if(!seen.insert(*next).second)fail(ReadError::invalid_database);
        if(*next==id)return true;
        next=published_entry(db,*next).parent;
    }
    return false;
}
std::string diff_cursor(const std::string& pin,const std::string& from,const SourceQuery& q,const DiffKey& key){
    auto token="cf1:"+hex_text(Json{{"s",pin},{"f",from},{"l",q.limit},{"k",key}}.dump());
    if(token.size()>2048)fail(ReadError::unsupported_query);
    return token;
}
DiffKey decode_diff_cursor(const std::string& token,const std::string& pin,const std::string& from,const SourceQuery& q){
    if(token.size()>2048||!token.starts_with("cf1:")||(token.size()-4)%2)fail(ReadError::invalid_query);
    std::string raw;
    for(std::size_t i=4;i<token.size();i+=2){
        int a=nibble(token[i]),b=nibble(token[i+1]);if(a<0||b<0)fail(ReadError::invalid_query);
        raw+=static_cast<char>(a*16+b);
    }
    auto v=Json::parse(raw,nullptr,false);
    if(!v.is_object()||v.size()!=4||!v.contains("s")||!v.contains("f")||!v.contains("l")||!v.contains("k")||
       !v.at("s").is_string()||!v.at("f").is_string()||!v.at("l").is_number_unsigned()||
       !v.at("k").is_array()||v.at("k").size()!=5)fail(ReadError::invalid_query);
    if(v.at("s")!=pin||v.at("f")!=from||v.at("l")!=q.limit)fail(ReadError::cursor_conflict);
    DiffKey key;constexpr std::size_t limits[]={64,64,256,512,16};
    for(std::size_t i=0;i<5;++i){
        if(!v.at("k")[i].is_string())fail(ReadError::invalid_query);
        key[i]=v.at("k")[i].get<std::string>();if(!valid_id(key[i],limits[i]))fail(ReadError::invalid_query);
    }
    return key;
}
constexpr const char* diff_from=R"SQL(
 FROM change_event e
 JOIN registry r ON r.id=e.registry_id
 JOIN record_identity ri ON ri.stable_id=e.stable_id AND ri.registry_id=e.registry_id
 JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id JOIN package p ON p.id=v.package_id
 JOIN source_checkpoint cp ON cp.id=e.evidence_checkpoint AND cp.registry_id=e.registry_id AND cp.scope_key=e.scope_key
 LEFT JOIN snapshot_record prior ON prior.snapshot_id=?2 AND prior.registry_id=e.registry_id AND prior.scope_key=e.scope_key AND prior.stable_id=e.stable_id
 LEFT JOIN observation bo ON bo.id=prior.observation_id
 LEFT JOIN snapshot_record next ON next.snapshot_id=e.snapshot_id AND next.registry_id=e.registry_id AND next.scope_key=e.scope_key AND next.stable_id=e.stable_id
 LEFT JOIN observation ao ON ao.id=next.observation_id
 WHERE e.snapshot_id=?1
)SQL";
void bind_diff(Statement& stmt,const std::string& pin,const std::string& from){
    bind_text(stmt,1,pin);bind_text(stmt,2,from);
}
Json diff_membership(Statement& stmt,int first){
    if(sqlite3_column_type(stmt.get(),first)==SQLITE_NULL)return nullptr;
    const auto availability=text(stmt,first,32),capability=text(stmt,first+1,32);
    Json raw=json_column(stmt,first+2);
    if(!raw.is_object())fail(ReadError::invalid_database);
    Json version=nullptr,revision=nullptr,variant=nullptr;
    if(raw.contains("identity")&&raw.at("identity").is_object()){
        const auto& identity=raw.at("identity");
        version=present_or_null(identity,"version");revision=present_or_null(identity,"revision");
        variant=present_or_null(identity,"variant");
        if((!version.is_null()&&(!version.is_string()||version.get_ref<const std::string&>().size()>256))||
           (!variant.is_null()&&!variant.is_object()))fail(ReadError::unsupported_query);
    }
    return Json{{"availability",availability},{"capability",capability},{"version",version},{"revision",revision},{"variant",variant}};
}
}
std::expected<SqlitePackageDetail,ReadError> SqliteSnapshotReader::snapshot_diff(const std::string& from,const SourceQuery& q) const{
    try{
        if(!impl_||!impl_->active)fail(ReadError::publication_unavailable);
        if(!impl_->explicit_snapshot||!valid_id(from,64)||q.limit==0||q.limit>100)fail(ReadError::invalid_query);
        auto* db=impl_->db.get();
        if(!history_member(db,impl_->channel_head,impl_->id)||!history_member(db,impl_->channel_head,from))
            fail(ReadError::snapshot_not_found);
        auto target=published_entry(db,impl_->id);
        std::optional<DiffKey> anchor;
        if(q.cursor)anchor=decode_diff_cursor(*q.cursor,impl_->id,from,q);
        if(!target.parent||*target.parent!=from)fail(ReadError::unsupported_query);
        if(anchor){
            auto sql=std::string("SELECT 1")+diff_from+
                " AND (r.provider_id,r.registry_key,e.scope_key,e.stable_id,e.event_kind)=(?3,?4,?5,?6,?7)";
            auto exact=prepare(db,sql.c_str());bind_diff(exact,impl_->id,from);
            for(int i=0;i<5;++i)bind_text(exact,i+3,(*anchor)[i]);
            if(step(exact)!=SQLITE_ROW)fail(ReadError::cursor_conflict);
            if(step(exact)!=SQLITE_DONE)fail(ReadError::invalid_database);
        }
        auto sql=std::string("SELECT r.provider_id,r.registry_key,e.scope_key,e.stable_id,e.event_kind,p.external_id,")
            +"e.evidence_kind,e.evidence_dimension,cp.upstream_token,e.reason,"
            +"prior.availability,prior.capability,bo.normalized,next.availability,next.capability,ao.normalized"
            +diff_from+" AND (?3=0 OR (r.provider_id,r.registry_key,e.scope_key,e.stable_id,e.event_kind)>(?4,?5,?6,?7,?8))"
            +" ORDER BY r.provider_id COLLATE BINARY,r.registry_key COLLATE BINARY,e.scope_key COLLATE BINARY,e.stable_id COLLATE BINARY,e.event_kind COLLATE BINARY LIMIT ?9";
        auto stmt=prepare(db,sql.c_str());bind_diff(stmt,impl_->id,from);
        require_ok(sqlite3_bind_int(stmt.get(),3,anchor?1:0));
        for(int i=0;i<5;++i)bind_text(stmt,i+4,anchor?(*anchor)[i]:"");
        require_ok(sqlite3_bind_int(stmt.get(),9,static_cast<int>(q.limit+1)));
        Json items=Json::array();bool more=false;DiffKey last;
        while(step(stmt)==SQLITE_ROW){
            if(items.size()==q.limit){more=true;break;}
            DiffKey key{text(stmt,0,64),text(stmt,1,64),text(stmt,2,256),text(stmt,3,512),text(stmt,4,16)};
            const auto package=text(stmt,5,512),checkpoint=text(stmt,8,1024),reason=text(stmt,9,1024);
            if(!valid_id(key[3],512)||!valid_id(package,512)||!valid_id(checkpoint,1024)||reason.empty())fail(ReadError::invalid_database);
            items.push_back({{"recordId",key[3]},{"sourceId",source_id(key[0],key[1],key[2])},{"packageId",package},
                {"eventKind",key[4]},{"evidenceKind",text(stmt,6,32)},{"evidenceDimension",text(stmt,7,16)},
                {"checkpoint",checkpoint},{"reason",reason},{"before",diff_membership(stmt,10)},{"after",diff_membership(stmt,13)}});
            last=std::move(key);
        }
        Json cursor=more?Json(diff_cursor(impl_->id,from,q,last)):Json(nullptr);
        Json result={{"format","cx-catalog-http/1"},{"kind","snapshot-diff"},{"snapshotId",impl_->id},{"fromSnapshotId",from},
            {"coverage",coverage(db,impl_->id)},{"warnings",Json::array({{{"code","recorded-events-only"},{"message","Only recorded publication change events are shown; omitted observations and unknown coverage do not establish removal or completeness."}}})},
            {"items",std::move(items)},{"pagination",{{"limit",q.limit},{"nextCursor",cursor}}}};
        return SqlitePackageDetail{impl_->id,result.dump(),200};
    }catch(const Failure& e){return std::unexpected(e.error);}
     catch(const std::exception&){return std::unexpected(ReadError::publication_unavailable);}
}

}
