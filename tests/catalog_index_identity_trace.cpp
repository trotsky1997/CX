// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"
#include <sqlite3.h>
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::upstream_native;
int main() {
    auto root=fs::temp_directory_path()/path("cx-index-identity-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
    Catalog c;c.root=root;c.manifest={{"snapshotId","S1"}};c.coverage={{"status","partial"}};
    Json r={{"id","A"},{"capability","metadata-only"},
      {"identity",{{"provider","p"},{"registry","r"},{"name","fmt"},{"version","1"}}},
      {"package",{{"name","fmt"},{"version","1"}}}};
    c.records=Json::array({r});
    Path db=root/"index.sqlite";(void)index_catalog(c,db);
    Query q;q.provider="p";q.registry="r";q.name="fmt";q.version="1";q.include_package=true;
    auto actual=query_catalog_index(db,q);
    assert(actual.at("records")==Json::array({r}));
    assert(actual.at("identityProjection")=="nested-identity/1");
    auto exec=[&](const char* sql){sqlite3* handle=nullptr;assert(sqlite3_open_v2(u8(db).c_str(),&handle,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
      assert(sqlite3_exec(handle,sql,nullptr,nullptr,nullptr)==SQLITE_OK);sqlite3_close(handle);};
    // Recreate the historical top-level projection columns and absent marker
    // on the genuine newly created DB; raw nested record remains intact.
    exec("DELETE FROM metadata WHERE key='identityProjection'; UPDATE records SET provider='',registry='',name='',version='';");
    actual=query_catalog_index(db,q);
    assert(actual.at("records")==Json::array({r}) && actual.at("identityProjection")=="legacy-read-through");
    c.manifest["snapshotId"]="S2";auto update=index_catalog_incremental(c,db);
    assert(update.at("changed")==1);
    actual=query_catalog_index(db,q);
    assert(actual.at("records")==Json::array({r}) && actual.at("snapshot").at("id")=="S2"
           && actual.at("identityProjection")=="nested-identity/1");
    // Current marker with stale columns must be diagnosed; filter cannot
    // silently hide the contradictory non-matching column.
    exec("UPDATE records SET provider='';");
    try{(void)query_catalog_index(db,q);assert(false);}catch(const internal::Failure& e){assert(e.code=="catalog.index.invalid_record");}
}
