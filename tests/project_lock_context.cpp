// SPDX-License-Identifier: Apache-2.0
#include "../src/project_lock_context.hpp"
#include <cassert>
#include <iostream>

int main(){
    using namespace cx;
    auto doc=parse_project_lock(R"({"format":1,"requests":{}})");
    assert(doc);
    assert(!parse_project_lock(R"({"format":1,"format":1,"requests":{}})"));
    assert(!parse_project_lock(R"({"format":2,"requests":{}})"));
    assert(!parse_project_lock(R"({"format":1,"requests":[]})"));
    assert(!parse_project_lock("{"));
    string deep=R"({"format":1,"requests":{"x":)";
    deep+=string(130,'[')+"0"+string(130,']')+"}}";
    assert(!parse_project_lock(deep));
    Strings roots{"app"};
    std::map<string,string> paths{{"app","app"}};
    assert(select_project_lock(*doc,"entry",roots,paths,false));
    auto absent=select_project_lock(*doc,"entry",roots,paths,true);
    assert(!absent && absent.error().code=="locked");
    auto package=[](const char* name,bool host=false) {
        return Json{{"source",name},{"config",{{"name",name},{"version","1.0.0"}}},
            {"registry",nullptr},{"editable",true},{"role",host?"host":"target"},
            {"edges",{{"dependencies",Json::array()},{"devDependencies",Json::array()},
                      {"tools",Json::array()},{"privateDependencies",Json::array()}}}};
    };
    Json row=package("app");
    Json entry={{"schema",project_lock_schema},{"resolver",2},{"manifest","toml/1.0"},{"roots",roots},
                {"packages",{{"app",row}}},{"compiler",Json::object()}};
    (*doc)["requests"]["entry"]=entry;
    assert(select_project_lock(*doc,"entry",roots,paths,true));
    auto test=[&](Json replacement,const char* code) {
        (*doc)["requests"]["entry"]=std::move(replacement);
        const auto result=select_project_lock(*doc,"entry",roots,paths,true);
        assert(!result && result.error().code==code);
    };
    Json changed=entry; changed["schema"]=1; test(changed,"lock");
    changed=entry;changed["roots"]=Strings{"elsewhere"};test(changed,"locked");
    changed=entry;changed["roots"]=Strings{"app","app"};test(changed,"lock");
    changed=entry;changed["packages"]["app"]["source"]="elsewhere";test(changed,"locked");
    changed=entry;changed["packages"]["app"]["editable"]=false;test(changed,"lock");
    changed=entry;changed["packages"]["app"]["config"]=Json::array();test(changed,"lock");
    changed=entry;changed["packageOnly"]=true;test(changed,"lock");
    changed=entry;changed.erase("compiler");changed["packageOnly"]=true;
    (*doc)["requests"]["entry"]=changed;
    assert(select_project_lock(*doc,"entry",roots,paths,true));
    auto graph=entry;
    auto& packages=graph["packages"];
    packages["lib"]=package("lib");
    packages["fixture"]=package("fixture");
    packages["host:tool"]=package("tool",true);
    packages["app"]["edges"]["dependencies"]=Strings{"lib"};
    packages["app"]["edges"]["privateDependencies"]=Strings{"lib"};
    packages["app"]["edges"]["devDependencies"]=Strings{"fixture"};
    packages["app"]["edges"]["tools"]=Strings{"host:tool"};
    (*doc)["requests"]["entry"]=graph;
    assert(select_project_lock(*doc,"entry",roots,paths,true));
    changed=graph;changed["packages"]["app"]["edges"]["dependencies"]=Strings{"missing"};test(changed,"lock");
    changed=graph;changed["packages"]["app"]["edges"]["dependencies"]=Strings{"lib","lib"};test(changed,"lock");
    changed=graph;changed["packages"]["lib"]["edges"]["dependencies"]=Strings{"app"};test(changed,"lock");
    changed=graph;changed["packages"]["lib"]["edges"]["dependencies"]=Strings{"lib"};test(changed,"lock");
    changed=graph;changed["packages"]["app"]["edges"]["dependencies"]=Strings{"host:tool"};test(changed,"lock");
    changed=graph;changed["packages"]["app"]["edges"]["tools"]=Strings{"lib"};test(changed,"lock");
    changed=graph;changed["packages"]["app"]["edges"]["privateDependencies"]=Strings{"fixture"};test(changed,"lock");
    changed=graph;changed["packages"]["unused"]=package("unused");test(changed,"lock");
    changed=graph;changed["packages"]["fixture"]["config"]["name"]="lib";test(changed,"lock");
    changed=graph;changed["packages"]["lib"]["config"].erase("version");test(changed,"lock");
    changed=graph;changed["packages"]["lib"]["registry"]={{"release",{{"version","2.0.0"}}}};
    changed["packages"]["lib"]["editable"]=false;test(changed,"lock");
    changed=graph;changed["packages"]["app"]["edges"].erase("tools");test(changed,"lock");
    std::cout<<"project lock shape/binding/selected graph: 30 checks passed\n";
}
