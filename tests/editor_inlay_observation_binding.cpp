// SPDX-License-Identifier: Apache-2.0
#include "editor_inlay_hints.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
int main() {
    const string uri="file:///hint.cpp", text="auto x = 1;\r\nf(x);\n";
    Json range={{"start",{{"line",0},{"character",0}}},{"end",{{"line",0},{"character",4}}}};
    Session s; s.snapshot=13;
    s.documents[uri]={{"version",4},{"text",text}};
    Json doc={{"version",4},{"sourceText",text},{"autoTypes",Json::array({{{"range",range},{"type","int"}}})}};
    s.provider_facts={{"snapshot",13},{"documents",{{uri,doc}}}};
    s.client_capabilities["textDocument"]["inlayHint"]["resolveSupport"]["properties"]=Json::array({"tooltip"});
    const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",0}}},{"end",{{"line",2},{"character",0}}}}}};
    const auto bound=inlay_hints(s,params);
    assert(bound.size()==1 && bound[0]["data"]["snapshot"]==13);
    assert(resolve_inlay_hint(s,bound[0])["tooltip"]=="Deduced type: int");
    auto& current=s.provider_facts["documents"][uri];
    for(int i=0;i<4;++i) {
        current=doc;s.provider_facts["snapshot"]=13;
        if(i==0)current.erase("sourceText");
        if(i==1)current["version"]=4.0;
        if(i==2)s.provider_facts.erase("snapshot");
        if(i==3)s.provider_facts["snapshot"]=13.0;
        const auto hints=inlay_hints(s,params);
        assert(hints.size()==1 && hints[0]["label"]==": int" && !hints[0].contains("data"));
        bool stale=false; try {resolve_inlay_hint(s,bound[0]);} catch(const RpcFault& e){stale=e.code==-32801;}
        assert(stale);
    }
    current=doc;s.provider_facts["snapshot"]=13;
    assert(resolve_inlay_hint(s,inlay_hints(s,params)[0])["tooltip"]=="Deduced type: int");
}
