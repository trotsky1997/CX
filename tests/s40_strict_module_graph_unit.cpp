// SPDX-License-Identifier: Apache-2.0
#include "native_strict_module_graph.hpp"
#include <iostream>
using namespace cx;
int main() {
    int checks=0;
    auto check=[&](bool ok){if(!ok)throw std::runtime_error("Strict module graph check "+std::to_string(checks));++checks;};
    Plan plan;
    Node a,b,app;a.id="a";b.id="b";app.id="app";
    a.cfg={{"exports",Strings{"a"}}};b.cfg={{"exports",Strings{"b"}}};app.cfg=Json::object();
    app.deps={"a","b"};plan.nodes={{"a",a},{"b",b},{"app",app}};
    StrictModuleUnit ua{"a","a.cppm","PUBLIC","/a.cppm"},ub{"b","b.cppm","PUBLIC","/b.cppm"},uc{"app","main.cpp","","/main.cpp"};
    check(strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"0.obj","provides":[{"logical-name":"a","is-interface":true}]}]})","0.obj",ua));
    check(strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"1.obj","provides":[{"logical-name":"b","is-interface":true}]}]})","1.obj",ub));
    check(strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"2.obj","requires":[{"logical-name":"a"},{"logical-name":"b"}]}]})","2.obj",uc));
    const auto valid=std::vector<StrictModuleUnit>{ua,ub,uc};
    auto graph=strict_module_graph(plan,valid);
    check(graph.valid&&graph.providers==2&&graph.edges==2&&graph.ordered==3);
    check(!strict_module_rule(R"({"version":1,"version":1,"revision":0,"rules":[]})","0.obj",ua));
    check(!strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"other.obj"}]})","0.obj",ua));
    check(!strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"0.obj","provides":[{"logical-name":"a","is-interface":false}]}]})","0.obj",ua));
    check(!strict_module_rule(R"({"version":1,"revision":0,"rules":[{"primary-output":"0.obj","requires":[{"logical-name":"a","lookup-method":"include-angle"}]}]})","0.obj",ua));
    auto bad=valid;bad[1].module="a";check(!strict_module_graph(plan,bad).valid);
    bad=valid;bad[2].imports={"missing"};check(!strict_module_graph(plan,bad).valid);
    bad=valid;bad[1].scope="PRIVATE";check(!strict_module_graph(plan,bad).valid);
    bad=valid;bad[1].scope="";check(!strict_module_graph(plan,bad).valid);
    auto limited=plan;limited.nodes.at("app").deps={"a"};check(!strict_module_graph(limited,valid).valid);
    auto cyclic=plan;cyclic.nodes.at("a").deps={"b"};cyclic.nodes.at("b").deps={"a"};
    bad=valid;bad[0].imports={"b"};bad[1].imports={"a"};check(!strict_module_graph(cyclic,bad).valid);
    bad=valid;bad[2].source=bad[0].source;check(!strict_module_graph(plan,bad).valid);
    std::cout<<"STRICT_MODULE_GRAPH_UNIT checks="<<checks<<" providers="<<graph.providers<<" edges="<<graph.edges<<" ordered="<<graph.ordered<<"\n";
}
