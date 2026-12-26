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
    Json row={{"source","app"},{"config",Json::object()},{"registry",nullptr},{"editable",true},{"role","target"}};
    Json entry={{"schema",1},{"resolver",2},{"manifest","toml/1.0"},{"roots",roots},
                {"packages",{{"app",row}}},{"compiler",Json::object()}};
    (*doc)["requests"]["entry"]=entry;
    assert(select_project_lock(*doc,"entry",roots,paths,true));
    auto test=[&](Json replacement,const char* code) {
        (*doc)["requests"]["entry"]=std::move(replacement);
        const auto result=select_project_lock(*doc,"entry",roots,paths,true);
        assert(!result && result.error().code==code);
    };
    Json changed=entry; changed["schema"]=2; test(changed,"lock");
    changed=entry;changed["roots"]=Strings{"elsewhere"};test(changed,"locked");
    changed=entry;changed["roots"]=Strings{"app","app"};test(changed,"lock");
    changed=entry;changed["packages"]["app"]["source"]="elsewhere";test(changed,"locked");
    changed=entry;changed["packages"]["app"]["editable"]=false;test(changed,"lock");
    changed=entry;changed["packages"]["app"]["config"]=Json::array();test(changed,"lock");
    changed=entry;changed["packageOnly"]=true;test(changed,"lock");
    changed=entry;changed.erase("compiler");changed["packageOnly"]=true;
    (*doc)["requests"]["entry"]=changed;
    assert(select_project_lock(*doc,"entry",roots,paths,true));
    std::cout<<"project lock shape/binding: 17 checks passed\n";
}
