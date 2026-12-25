// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_sqlite_data.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>
using namespace cx_index_local;
using Json=nlohmann::json;
int main(int argc,char** argv){
    assert(argc==2);
    for(auto sid:{"S1","S2"}){
        auto reader=SqliteSnapshotReader::open(argv[1],"local",sid); assert(reader);
        PackageQuery q; q.query="Fm"; auto page=reader->suggestions(q); assert(page);
        auto all=Json::parse(page->json);assert(all.at("snapshotId")==sid);std::cout<<all.dump()<<'\n';
        q.query="FMT";q.provider="fixture-c";q.registry="local";q.limit=1;
        auto exact=reader->suggestions(q);assert(exact);
        assert(Json::parse(exact->json).at("items").at(0).at("nativeId")== (std::string(sid)=="S1"?"C-r1":"C-r2"));
        for (auto literal:{"%","_","mt","Fmt's"}){q.query=literal;auto p=reader->suggestions(q);assert(p&&Json::parse(p->json)["items"].empty());}
        q.query="fmt";q.provider="FIXTURE-C";assert(Json::parse(reader->suggestions(q)->json)["items"].empty());
        q.limit=101;assert(!reader->suggestions(q));q.limit=1;q.cursor="opaque";assert(!reader->suggestions(q));
    }
}
