// SPDX-License-Identifier: Apache-2.0
#include "manifest.hpp"
#include <cassert>
using namespace cx;
int main() {
    const Json action={{"id","future"},{"program","python3"},{"arguments",Json::array({"generator.py"})},
                       {"inputs",Json::array({"generator.py"})},{"outputs",Json::array({"future/result.cpp"})},
                       {"origin",{{"file","CMakeLists.txt"},{"line",6},{"column",1}}}};
    auto config=Json{{"name","projection"},{"version","0.1.0"},{"cpp",23},
                     {"native",{{"kind","app"},{"sources",Json::array({"main.cpp"})}}}};
    auto check=[&](const Json& provenance,const char* field,const char* public_field) {
        auto doc=config;auto row=action;row["provenance"]=provenance;
        doc["native"][field]={{"schema","cx-generated-plan/1"},{"actions",Json::array({row})}};
        const auto emitted=manifest_document(doc);
        const auto& wrapper=emitted.at("native").at(public_field);
        assert(wrapper.at("schema")=="cx-generated-plan/1");
        assert(wrapper.at("actions").at(0).at("provenance")==provenance);
        const auto roundtrip=check_manifest(parse_toml(emit_toml(emitted),"cx.toml"),"cx.toml",false);
        assert(roundtrip.at("native").at(field)==doc.at("native").at(field));
    };
    for(const auto& provenance : {Json{{"frontend","cmake"},{"configuration","Debug"}},
                                  Json::array({Json{{"frontend","ninja"}}, "literal", 4})}) {
        check(provenance,"generators","generators");
        check(provenance,"generatorsDev","generators-dev");
        check(provenance,"generatorsRelease","generators-release");
    }
    auto reject=[&](const Json& wrapper,const char* field){
        auto doc=config;doc["native"]["generators"]=wrapper;
        bool rejected=false;
        try {(void)manifest_document(doc);} catch(const internal::Failure& e) {
            assert(e.code=="toml" && string(e.what()).find(field)!=string::npos);rejected=true;
        }
        assert(rejected);
    };
    for(const auto& invalid : {Json("text"),Json(3),Json(nullptr)}) {
        auto row=action;row["provenance"]=invalid;
        reject(Json{{"actions",Json::array({row})}},"provenance");
    }
    reject(Json{{"schema","cx-generated-plan/2"},{"actions",Json::array({action})}},"schema");
    auto old=config;old["native"]["generators"]={{"actions",Json::array({action})}};
    assert(!manifest_document(old).at("native").at("generators").contains("schema"));
}
