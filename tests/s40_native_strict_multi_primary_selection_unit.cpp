// SPDX-License-Identifier: Apache-2.0
#include "native_strict_module_execution.hpp"
#include <iostream>
using namespace cx;
int main() {
    Plan plan;plan.roots={"app"};
    Node a,b,app;a.id="a";b.id="b";app.id="app";
    a.deps={"b"};app.deps={"a"};
    a.cfg={{"cpp",23},{"exports",Strings{"a","extra"}},{"native",{{"kind","static"},{"modules",true},
        {"sources",Strings{"a.cppm","extra.cppm","helper.cpp"}},{"moduleInterfaces",{{"a.cppm","PUBLIC"},{"extra.cppm","PUBLIC"}}}}}};
    b.cfg={{"cpp",23},{"exports",Strings{"b"}},{"native",{{"kind","static"},{"modules",true},
        {"sources",Strings{"b.cppm"}},{"moduleInterfaces",{{"b.cppm","PUBLIC"}}}}}};
    app.cfg={{"cpp",23},{"native",{{"kind","app"},{"modules",true},{"sources",Strings{"main.cpp"}},{"output","target"}}}};
    plan.nodes={{"a",a},{"b",b},{"app",app}};
    Options opt;opt.compiler="native-strict";opt.command="build";opt.offline=true;
    std::vector<StrictModuleUnit> units={
        {"b","b.cppm","PUBLIC","/b.cppm","b",{}},
        {"a","a.cppm","PUBLIC","/a.cppm","a",{"b"}},
        {"a","extra.cppm","PUBLIC","/extra.cppm","extra",{"a"}},
        {"a","helper.cpp","","/helper.cpp","",{}},
        {"app","main.cpp","","/main.cpp","",{"extra"}}};
    unsigned checks=0;
    auto test=[&](const Plan& p,const std::vector<StrictModuleUnit>& u,bool groups,bool ok) {
        bool passed=false;
        try {
            auto result=native_strict_module_application(p,opt,StrictModuleGraphObservation{u,{{"graphValidated",true}}},true,groups);
            passed=true;
            if(ok&&(!result.source_groups||result.support_units!=1||
               result.program.sources!=Strings{"/helper.cpp","/b.cppm","/a.cppm","/extra.cppm","/main.cpp"}||
               result.graph.at("providerPackages")!=2||result.graph.at("multiPrimaryProviderPackages")!=1))
                throw std::runtime_error("valid multi-primary source order mismatch");
        }catch(const internal::Failure&){passed=false;}
        if(passed!=ok)throw std::runtime_error("multi-primary selection check "+std::to_string(checks));
        ++checks;
    };
    test(plan,units,true,true);
    test(plan,units,false,false);
    auto bad_plan=plan;bad_plan.nodes.at("a").cfg["exports"]=Strings{"a"};test(bad_plan,units,true,false);
    auto bad=units;bad[2].module="unknown";test(plan,bad,true,false);
    bad=units;bad[4].imports={"a"};test(plan,bad,true,false);
    bad=units;bad[1].imports.clear();test(plan,bad,true,false);
    bad=units;bad[4].imports={"extra","b"};test(plan,bad,true,false);
    bad=units;bad[1].imports={"b","extra"};test(plan,bad,true,false);
    bad=units;bad[3].relative="unselected.cpp";test(plan,bad,true,false);
    bad=units;bad.erase(bad.begin()+3);bad_plan=plan;bad_plan.nodes.at("a").cfg["native"]["sources"]=Strings{"a.cppm","extra.cppm"};test(bad_plan,bad,true,false);
    bad=units;bad[2].scope="PRIVATE";test(plan,bad,true,false);
    std::cout<<"STRICT_MULTI_PRIMARY_SELECTION_UNIT checks="<<checks<<"\n";
}
