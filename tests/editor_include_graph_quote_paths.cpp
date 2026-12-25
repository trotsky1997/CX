// SPDX-License-Identifier: Apache-2.0
#include "editor_include_graph.hpp"
#include "editor_protocol.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    Session s;s.root=path("/fixture");s.snapshot=7;
    const string main="file:///fixture/src/main.cpp",local="file:///fixture/src/local.hpp",
        quote="file:///fixture/quotes/a.hpp",regular="file:///fixture/regular/a.hpp",
        quote_local="file:///fixture/quotes/local.hpp";
    const string text="#include \"a.hpp\"\n#include <a.hpp>\n#include \"local.hpp\"\nimport \"a.hpp\";\n";
    s.documents[main]={{"text",text},{"version",3}};
    for(const auto& uri:{local,quote,regular,quote_local}) s.documents[uri]={{"text",""},{"version",1}};
    s.project_context={{"projects",Json::array({{{"contexts",Json::array({
        {{"uri",main},{"directory","/fixture"},{"target","app"},{"profile","debug"},
         {"arguments",Json::array({"cxc","-I","regular","-iquote","quotes"})}}
    })}}})}};
    const auto graph=include_graph(s,Json::object());
    require(graph["edges"].size()==4 && graph["unresolved"].empty(),"quote path source candidate missing");
    const auto& edges=graph["edges"];
    require(edges[0]["to"]==quote && edges[1]["to"]==regular&&edges[2]["to"]==local&&edges[3]["to"]==quote,
        "quote-only search order or angle exclusion incorrect");
    require(graph["snapshot"]==7&&graph["versions"][main]==3&&graph["compilerDependencies"]==false,"candidate scope changed");
    s.configuration["cxlsp"]["target"]="other";
    const auto unselected=include_graph(s,Json::object());
    require(unselected["edges"].size()==1&&unselected["edges"][0]["to"]==local&&unselected["unresolved"].size()==3,
        "unselected target inherited quote directory");
    auto& context=s.project_context["projects"][0]["contexts"][0];
    context.erase("target");
    const auto absent_target=include_graph(s,Json::object());
    require(absent_target["edges"].size()==1&&absent_target["edges"][0]["to"]==local&&
        absent_target["unresolved"].size()==3,"unbound target inherited directory");
    s.configuration["cxlsp"]["target"]="app";
    context["target"]="app";
    s.configuration["cxlsp"]["profile"]="debug";
    context.erase("profile");
    const auto absent_profile=include_graph(s,Json::object());
    require(absent_profile["edges"].size()==1&&absent_profile["edges"][0]["to"]==local&&
        absent_profile["unresolved"].size()==3,"unbound profile inherited directory");
    context["profile"]="debug";
    require(include_graph(s,Json::object())["edges"].size()==4,"exact selected context lost");
    s.configuration["cxlsp"]["target"]="";
    s.configuration["cxlsp"]["profile"]="";
    context.erase("target"); context.erase("profile");
    require(include_graph(s,Json::object())["edges"].size()==4,"unselected legacy context lost");
}
