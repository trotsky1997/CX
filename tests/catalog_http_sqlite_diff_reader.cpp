// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_sqlite_data.hpp"
#include <cx/json_profile.hpp>
#include <cassert>
#include <iostream>
using Json=nlohmann::json;
using namespace cx_index_local;
static void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto s2=SqliteSnapshotReader::open(file,"local","S2"),s3=SqliteSnapshotReader::open(file,"local","S3");
    auto foreign=SqliteSnapshotReader::open(file,"local","U1");auto current=SqliteSnapshotReader::open(file,"local");
    assert(s2&&s3&&foreign&&current);
    SourceQuery q;q.limit=1;auto first=s2->snapshot_diff("S1",q);assert(first&&first->status==200);
    auto a=Json::parse(first->json);assert(a.at("snapshotId")=="S2"&&a.at("fromSnapshotId")=="S1"&&a.at("items").size()==1);
    assert(a.at("items")[0].at("recordId")=="AA-r1"&&a.at("items")[0].at("eventKind")=="add"&&a.at("items")[0].at("before").is_null());
    q.cursor=a.at("pagination").at("nextCursor").get<std::string>();
    auto rest=s2->snapshot_diff("S1",q);assert(rest&&rest->status==200);
    auto b=Json::parse(rest->json);assert(b.at("items").size()==1&&b.at("items")[0].at("recordId")=="C-r2"&&b.at("items")[0].at("eventKind")=="add");
    assert(b.at("items")[0].at("before").is_null()&&b.at("items")[0].at("after").at("revision")=="r2");
    assert(b.at("pagination").at("nextCursor").is_null());trace("S2-first",a);trace("S2-rest",b);
    auto update=s3->snapshot_diff("S2",SourceQuery{});assert(update&&update->status==200);
    auto u=Json::parse(update->json);
    assert(u.at("items").size()==1&&u.at("items")[0].at("recordId")=="C-r2"&&u.at("items")[0].at("eventKind")=="update");
    assert(u.at("items")[0].at("before")==u.at("items")[0].at("after"));trace("S3-explicit-update",u);
    auto stale=s3->snapshot_diff("S2",q);assert(!stale&&stale.error()==ReadError::cursor_conflict);
    auto changed=q;changed.limit=2;auto bad_limit=s2->snapshot_diff("S1",changed);assert(!bad_limit&&bad_limit.error()==ReadError::cursor_conflict);
    auto nonparent=s3->snapshot_diff("S1",SourceQuery{});assert(!nonparent&&nonparent.error()==ReadError::unsupported_query);
    auto wrong_channel=s3->snapshot_diff("U1",SourceQuery{});assert(!wrong_channel&&wrong_channel.error()==ReadError::snapshot_not_found);
    auto foreign_pin=foreign->snapshot_diff("S1",SourceQuery{});assert(!foreign_pin&&foreign_pin.error()==ReadError::snapshot_not_found);
    auto unpinned=current->snapshot_diff("S2",SourceQuery{});assert(!unpinned&&unpinned.error()==ReadError::invalid_query);
    auto malformed=q;malformed.cursor="cf1:bad";auto bad=s2->snapshot_diff("S1",malformed);assert(!bad&&bad.error()==ReadError::invalid_query);
    trace("controls",Json{{"staleCursor",true},{"changedLimit",true},{"nonparentUnsupported",true},{"foreignNotFound",true},{"unpinnedRejected",true},{"malformedRejected",true}});
}
