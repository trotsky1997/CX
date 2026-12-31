// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_sqlite_data.hpp"
#include <cx/json_profile.hpp>
#include <sqlite3.h>
#include <cassert>
#include <iostream>
#include <memory>
#include <string_view>

using namespace cx_index_local;
using Json=nlohmann::json;
namespace {
std::string db_name(const std::filesystem::path& path){
    auto encoded=path.u8string();
    return std::string(reinterpret_cast<const char*>(encoded.data()),encoded.size());
}
Json decoded(const SqliteSnapshot& s){return Json::parse(s.current_json);}
Json decoded(const SqlitePackagePage& s){return Json::parse(s.json);}
void trace(const char* name,const Json& body){std::cout<<Json{{"state",name},{"body",body}}.dump()<<'\n';}
void publish_fixture(const std::filesystem::path& file,const std::string& channel,
                     const std::string& old,const std::string& next){
    sqlite3* raw=nullptr;
    assert(sqlite3_open_v2(db_name(file).c_str(),&raw,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close_v2)> db(raw,sqlite3_close_v2);
    assert(sqlite3_exec(raw,"PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON; BEGIN IMMEDIATE;",nullptr,nullptr,nullptr)==SQLITE_OK);
    sqlite3_stmt* stmt=nullptr;
    assert(sqlite3_prepare_v2(raw,"INSERT INTO publish_snapshot VALUES(?,?,?,?)",-1,&stmt,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> insert(stmt,sqlite3_finalize);
    const auto manifest=Json{{"snapshotId",next}}.dump();
    int i=1;for(const auto* value:{&channel,&next,&old,&manifest})
        assert(sqlite3_bind_text(stmt,i++,value->c_str(),static_cast<int>(value->size()),SQLITE_TRANSIENT)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_DONE);insert.reset();
    assert(sqlite3_exec(raw,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
}
Json providers(const Json& page){
    Json result=Json::array();
    for(const auto& item:page.at("items"))result.push_back(item.at("coordinate").at("provider"));
    return result;
}
void current(const std::filesystem::path& db){
    auto reader=SqliteSnapshotReader::open(db,"fixture");assert(reader);
    auto first=reader->read();assert(first&&first->id=="A");
    auto a=decoded(*first);assert(a["item"]["publishedAt"].is_string()&&a["coverage"]["status"]=="unknown");
    assert(a["coverage"]["sources"].size()==2);
    for(const auto& source:a["coverage"]["sources"]){
        assert(source["current"]=="complete"&&source["history"]=="unknown"&&source["target"]=="unknown");
        assert(source["observedRecordCount"].is_null());
    }
    trace("current-A",a);
    auto staging=SqliteSnapshotReader::open(db,"fixture","B");assert(!staging&&staging.error()==ReadError::snapshot_not_found);
    auto absent=SqliteSnapshotReader::open(db,"fixture","missing");assert(!absent&&absent.error()==ReadError::snapshot_not_found);
    auto channel=SqliteSnapshotReader::open(db,"missing-channel");assert(!channel&&channel.error()==ReadError::publication_unavailable);
    auto nonexistent=db.parent_path()/"missing.sqlite";
    assert(!std::filesystem::exists(nonexistent));
    auto unavailable=SqliteSnapshotReader::open(nonexistent,"fixture");assert(!unavailable&&!std::filesystem::exists(nonexistent));
    publish_fixture(db,"fixture","A","B");
    auto still=reader->read();assert(still&&still->current_json==first->current_json);
    trace("reader-A-after-B",decoded(*still));
    auto latest=SqliteSnapshotReader::open(db,"fixture");assert(latest);
    auto last=latest->read();assert(last&&last->id=="B");
    auto b=decoded(*last);for(const auto& source:b["coverage"]["sources"])assert(source["current"]=="partial");
    trace("current-B",b);
    auto pinned=SqliteSnapshotReader::open(db,"fixture","A");assert(pinned);
    auto old=pinned->read();assert(old&&old->current_json==first->current_json);
    trace("current-controls",Json{{"not-published","not-found"},{"missing","not-found"},{"missing-file-created",false},{"missing-channel","unavailable"}});
}
void packages(const std::filesystem::path& db){
    auto pinned=SqliteSnapshotReader::open(db,"local","S1");assert(pinned);
    PackageQuery query;query.query="fmt";query.limit=2;
    auto first=pinned->packages(query);assert(first);
    auto a=decoded(*first);assert(providers(a)==Json::array({"fixture-a","fixture-b"}));
    auto cursor=a["pagination"]["nextCursor"].get<std::string>();trace("packages-S1-first",a);
    auto rest=query;rest.cursor=cursor;
    auto remaining=pinned->packages(rest);assert(remaining);
    auto old=decoded(*remaining);assert(providers(old)==Json::array({"fixture-c"}));
    assert(old["pagination"]["nextCursor"].is_null());trace("packages-S1-rest",old);
    auto no_pin=SqliteSnapshotReader::open(db,"local");assert(no_pin);
    auto missing_pin=no_pin->packages(rest);assert(!missing_pin&&missing_pin.error()==ReadError::invalid_query);
    auto wrong=rest;wrong.provider="fixture-c";auto conflict=pinned->packages(wrong);
    assert(!conflict&&conflict.error()==ReadError::cursor_conflict);
    auto malformed=rest;malformed.cursor="cp1:broken";auto invalid=pinned->packages(malformed);
    assert(!invalid&&invalid.error()==ReadError::invalid_query);
    publish_fixture(db,"local","S1","S2");
    auto stable=pinned->packages(rest);assert(stable&&stable->json==remaining->json);
    trace("packages-S1-rest-after-S2",decoded(*stable));
    auto current=SqliteSnapshotReader::open(db,"local");assert(current);
    auto b1=current->packages(query);assert(b1);
    auto b=decoded(*b1);assert(b["snapshotId"]=="S2"&&providers(b)==Json::array({"fixture-a","fixture-aa"}));
    auto next_query=query;next_query.cursor=b["pagination"]["nextCursor"].get<std::string>();
    auto explicit_new=SqliteSnapshotReader::open(db,"local","S2");assert(explicit_new);
    auto next=explicit_new->packages(next_query);assert(next);
    auto b_rest=decoded(*next);assert(providers(b_rest)==Json::array({"fixture-b","fixture-c"}));
    assert(b_rest["items"][1]["packageId"]==old["items"][0]["packageId"]&&b_rest["items"][1]["coverage"]=="partial");
    assert(b_rest["pagination"]["nextCursor"].is_null());
    trace("packages-S2-first",b);trace("packages-S2-rest",b_rest);
    auto wrong_snapshot=explicit_new->packages(rest);assert(!wrong_snapshot&&wrong_snapshot.error()==ReadError::cursor_conflict);
    PackageQuery exact;exact.provider="fixture-c";auto selected=explicit_new->packages(exact);assert(selected);
    assert(providers(decoded(*selected))==Json::array({"fixture-c"}));
    // Plain literal search controls on actual published name/description.
    PackageQuery rank;rank.query="library";auto descriptions=explicit_new->packages(rank);assert(descriptions);
    assert(providers(decoded(*descriptions))==Json::array({"fixture-a","fixture-aa","fixture-b","fixture-c"}));
    rank.query="%";auto literal=explicit_new->packages(rank);assert(literal&&decoded(*literal)["items"].empty());
    trace("package-controls",Json{{"without-pin","invalid-query"},{"wrong-filter","cursor-conflict"},
          {"wrong-snapshot","cursor-conflict"},{"malformed","invalid-query"},{"literal-percent","no-match"}});
}
}
int main(int argc,char** argv){
    assert(argc==3);
    const std::string_view mode=argv[1];
    if(mode=="current")current(argv[2]);
    else if(mode=="packages")packages(argv[2]);
    else return 2;
}
