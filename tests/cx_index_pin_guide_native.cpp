// SPDX-License-Identifier: Apache-2.0
// Execute the actual authored guide recipe, not an included test entry point.
#include "catalog_http_local.hpp"
#include <cx/api/test_client.hpp>
#include <cx/json_profile.hpp>
#include <sqlite3.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
using Json=nlohmann::json;
namespace {
std::string bytes(const cx::http::Response& response){
    std::string text;for(auto b:response.body)text.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return text;
}
Json providers(const Json& page){
    Json result=Json::array();for(const auto& item:page.at("items"))result.push_back(item.at("coordinate").at("provider"));return result;
}
Json execute(cx::api::TestClient& client,const std::string& label,const Json& snippet,const std::string& cursor={},unsigned expected_status=200,
             const std::string& control_key={},const std::string& control_value={}){
    assert(snippet.at("method")=="GET");
    const auto path=snippet.at("path").get<std::string>();
    cx::api::TestRequest request("GET",path);
    Json actual=Json::array();std::set<std::string> seen;
    for(const auto& pair:snippet.at("query")){
        auto key=pair.at(0).get<std::string>(),value=pair.at(1).get<std::string>();
        assert(seen.insert(key).second);
        if(value=="<S1_CURSOR>"){assert(key=="cursor"&&!cursor.empty());value=cursor;}
        else assert(value.find('<')==std::string::npos&&value.find('>')==std::string::npos);
        if(key==control_key)value=control_value;
        request.query(key,value);actual.push_back(Json::array({key,value}));
    }
    if(!control_key.empty()&&!seen.contains(control_key)){request.query(control_key,control_value);actual.push_back(Json::array({control_key,control_value}));}
    auto result=client.send(request);assert(result&&result->response.status==expected_status);
    const auto body=Json::parse(bytes(result->response));
    std::cout<<Json{{"state",label},{"authored",snippet.at("raw")},{"method","GET"},{"path",path},
        {"query",actual},{"status",result->response.status},{"value",body}}.dump()<<'\n';
    return body;
}
void publish_s2(const std::filesystem::path& file){
    // Trusted fixture-only publisher, not part of authored GET workflow.
    sqlite3* raw=nullptr;const auto encoded=file.u8string();
    const std::string filename(reinterpret_cast<const char*>(encoded.data()),encoded.size());
    assert(sqlite3_open_v2(filename.c_str(),&raw,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close_v2)> db(raw,sqlite3_close_v2);
    assert(sqlite3_exec(raw,"PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON; BEGIN IMMEDIATE;",nullptr,nullptr,nullptr)==SQLITE_OK);
    sqlite3_stmt* statement=nullptr;assert(sqlite3_prepare_v2(raw,"INSERT INTO publish_snapshot VALUES(?,?,?,?)",-1,&statement,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> insert(statement,sqlite3_finalize);
    assert(sqlite3_bind_text(statement,1,"local",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,2,"S2",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,3,"S1",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,4,R"({"snapshotId":"S2"})",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_step(statement)==SQLITE_DONE);insert.reset();
    assert(sqlite3_exec(raw,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
    std::cout<<Json{{"state","fixture-published-S2"},{"channel","local"},{"previous","S1"},{"published","S2"}}.dump()<<'\n';
}
}
int main(int argc,char** argv){
    assert(argc==3);const std::filesystem::path file=argv[1];
    std::ifstream input(argv[2]);assert(input);Json recipe;input>>recipe;
    assert(recipe.is_object()&&recipe.size()==3);
    cx::api::App app;assert(cx_index_local::add_sqlite_catalog_current_route(app,file,"local"));
    cx::api::TestClient client(app);
    const auto a=execute(client,"authored-first",recipe.at("first"));
    assert(a.at("snapshotId")=="S1"&&providers(a)==Json::array({"fixture-a","fixture-b"}));
    const auto cursor=a.at("pagination").at("nextCursor").get<std::string>();assert(!cursor.empty());
    publish_s2(file);
    const auto old=execute(client,"authored-continuation",recipe.at("continuation"),cursor);
    assert(old.at("snapshotId")=="S1"&&providers(old)==Json::array({"fixture-c"})&&old.at("pagination").at("nextCursor").is_null());
    const auto current=execute(client,"authored-current",recipe.at("current"));
    assert(current.at("snapshotId")=="S2"&&providers(current)==Json::array({"fixture-a","fixture-aa"}));
    const auto unchanged=execute(client,"authored-first-replay",recipe.at("first"));
    assert(unchanged==a);
    const auto wrong=execute(client,"negative-changed-pin",recipe.at("continuation"),cursor,409,"snapshot","S2");
    const auto changed=execute(client,"negative-changed-filter",recipe.at("continuation"),cursor,409,"provider","fixture-c");
    assert(wrong.at("code")=="cursor-conflict"&&changed.at("code")=="cursor-conflict");
}
