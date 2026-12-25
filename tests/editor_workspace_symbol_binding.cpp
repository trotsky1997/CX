// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_symbol_resolve.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const string uri="file:///workspace.cpp";
    const string text="int f();\n";
    const Json range={{"start",{{"line",0},{"character",0}}},{"end",{{"line",0},{"character",8}}}};
    const Json id={{"provider","fixture-provider"},{"id","symbol-f"}};
    Session s;
    s.snapshot=9;
    s.documents[uri]={{"version",7},{"text",text}};
    s.provider_facts={{"snapshot",9},{"provider","fixture-provider"},{"documents",Json::object()}};
    auto& doc=s.provider_facts["documents"][uri];
    doc={{"version",7},{"sourceText",text},{"symbols",Json::array({
        {{"name","scope"},{"kind",3},{"uri",uri},{"version",7},{"children",Json::array({
            {{"name","f"},{"kind",12},{"identity",id},{"uri",uri},{"version",7},{"range",range}}
        })}}
    })}};
    auto& parent=doc["symbols"][0];
    auto& symbol=parent["children"][0];
    // Ordinary resolution payload shape for a current provider declaration.
    const Json item={{"name","f"},{"kind",12},{"location",{{"uri",uri}}},
        {"data",{{"provider","cxlsp-workspace-symbol"},{"snapshot",9},{"uri",uri},
            {"version",7},{"identity",id},{"path",Json::array({0,0})},{"kind",12}}}};
    const auto expect_current=[&](){
        const auto r=resolve_workspace_symbol(s,item);
        require(r.at("location").at("uri")==uri&&r.at("location").at("range")==range,"exact current location missing");
        require(r.at("data")==item.at("data"),"identity changed");
    };
    const auto expect_stale=[&](){
        bool stale=false;
        try{(void)resolve_workspace_symbol(s,item);}catch(const RpcFault& e){stale=e.code==-32802;}
        require(stale,"explicit stale symbol binding resolved");
    };
    expect_current();
    symbol["uri"]="file:///other.cpp";expect_stale();symbol["uri"]=uri;
    symbol["version"]=6;expect_stale();symbol["version"]=7;
    symbol["version"]=7.0;expect_stale();symbol["version"]=7;
    symbol["uri"]=nullptr;expect_stale();symbol["uri"]=uri;
    parent["version"]=6;expect_stale();parent["version"]=7;
    parent["uri"]="file:///other.cpp";expect_stale();parent["uri"]=uri;
    symbol.erase("uri");symbol.erase("version");
    parent.erase("uri");parent.erase("version");
    expect_current();
}
