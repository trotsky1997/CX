// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_transitive.hpp"
#include <cassert>

using namespace cx::upstream_native;

static Json record(const char *id, const char *provider, const char *registry,
                   const char *name, Json deps=Json::array()) {
    return Json{{"id",id},{"identity",{{"provider",provider},{"registry",registry},{"name",name},{"version","1"}}},
                {"package",{{"dependencies",deps}}}};
}

int main() {
    Catalog c; c.records=Json::array({
        record("a","p","r","a",Json::array({Json{{"name","b"},{"provider","p"},{"registry","r"}}})),
        record("b","p","r","b",Json::array({"c"})),
        record("c","p","r","c",Json::array({"a"})),
        record("other","q","r","b"),
        record("b2","p","r","b")
    });
    TransitiveQuery q; q.id="a"; q.provider="p"; q.registry="r"; q.max_depth=8; q.max_nodes=20;
    Json out=explore_catalog_transitive({c},q);
    assert(out["edges"].size()>=3);
    assert(!out["ambiguous"].empty());
    assert(out["nodeBudget"]["visited"]<=20);
    q.id="missing"; bool missing=false; try { (void)explore_catalog_transitive({c},q); } catch (...) { missing=true; }
    assert(missing);
    Catalog chain; chain.records=Json::array({
        record("root","p","r","root",Json::array({"middle"})),
        record("middle","p","r","middle",Json::array({"leaf"})),
        record("leaf","p","r","leaf"),
        record("outside","other","r","middle",Json::array({"leaf"}))
    });
    q.id="leaf"; q.direction="dependents";
    const auto incoming=explore_catalog_transitive({chain},q);
    assert(incoming.at("paths").size()==3 && incoming.at("edges").size()==2);
    chain.records[0]["package"]["dependencies"]=Json::array({"middle","leaf"});
    q.id="root"; q.direction="dependencies"; q.max_nodes=2;
    const auto limited=explore_catalog_transitive({chain},q);
    assert(limited.at("nodeBudget").at("visited")==2);
    assert(limited.at("nodeBudget").at("truncated")==true);
    return 0;
}
