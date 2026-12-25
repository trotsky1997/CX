// SPDX-License-Identifier: Apache-2.0
#include "editor_inlay_hints.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
int main() {
    const string uri="file:///observed.cpp", text="f(42);\r\n";
    const Json point={{"line",0},{"character",2}};
    const Json range={{"start",point},{"end",{{"line",0},{"character",4}}}};
    const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",0}}},{"end",{{"line",1},{"character",0}}}}}};
    Session s;s.snapshot=8;s.documents[uri]={{"version",7},{"text",text}};
    const Json doc={{"version",7},{"sourceText",text},{"calls",Json::array({{{"arguments",Json::array({{{"range",range},{"parameterName","count"}}})}}})}};
    s.client_capabilities["textDocument"]["inlayHint"]["resolveSupport"]["properties"]=Json::array({"tooltip"});
    s.provider_facts={{"snapshot",8},{"documents",{{uri,doc}}}};
    const auto issued=inlay_hints(s,params).at(0);
    for(const string state:{"bound","source_missing","source_different","generation_missing","generation_float","version_float","rebound"}){
        s.provider_facts={{"snapshot",8},{"documents",{{uri,doc}}}};
        auto& row=s.provider_facts["documents"][uri];
        if(state=="source_missing")row.erase("sourceText");
        if(state=="source_different")row["sourceText"]="f(43);\r\n";
        if(state=="generation_missing")s.provider_facts.erase("snapshot");
        if(state=="generation_float")s.provider_facts["snapshot"]=8.0;
        if(state=="version_float")row["version"]=7.0;
        const auto hints=inlay_hints(s,params);
        Json resolution;
        try { resolution=resolve_inlay_hint(s,issued); } catch(const RpcFault& e){ resolution={{"error",e.code}}; }
        const bool bound=state=="bound"||state=="rebound";
        if(bound) { if(hints.size()!=1||!hints[0].contains("data")||resolution.at("tooltip")!="Parameter: count")throw std::runtime_error("bound mismatch");}
        else {if(resolution.value("error",0)!=-32801 || (state=="source_different" ? !hints.empty() : hints.size()!=1||hints[0].contains("data")))throw std::runtime_error("fallback mismatch");}
        std::cout<<Json{{"state",state},{"hints",hints},{"resolution",resolution}}.dump()<<'\n';
    }
}
