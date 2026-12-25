// SPDX-License-Identifier: Apache-2.0
#include "editor_inlay_hints.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json pos(int l,int c){return {{"line",l},{"character",c}};}
Json range(int l,int a,int b){return {{"start",pos(l,a)},{"end",pos(l,b)}};}
int main(){
    const string uri="file:///inlay.cpp";
    for(const string ending:{"\n","\r\n","\r"}){
        const string text="auto"+ending+"int y;"+ending;
        Session s;s.snapshot=9;
        s.documents[uri]={{"version",3},{"text",text}};
        s.provider_facts={{"snapshot",9},{"documents",{{uri,{{"version",3},{"sourceText",text},
            {"autoTypes",Json::array({{{"range",range(0,0,4)},{"type","int"}},
                                     {{"range",range(1,0,3)},{"type","long"}}})}}}}}};
        s.client_capabilities["textDocument"]["inlayHint"]["resolveSupport"]["properties"]=Json::array({"tooltip"});
        const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",pos(0,0)},{"end",pos(2,0)}}}};
        const auto hints=inlay_hints(s,params);
        require(hints.size()==2&&hints[0].at("position")==pos(0,4),"valid EOL hint not issued");
        require(!hints[0].contains("tooltip")&&hints[0].at("data").at("snapshot")==9,"deferred EOL hint contract");
        const auto first=resolve_inlay_hint(s,hints[0]);
        require(first.at("position")==pos(0,4)&&first.at("tooltip")=="Deduced type: int","valid EOL hint tooltip not resolved");
        const auto second=resolve_inlay_hint(s,hints[1]);
        require(second.at("position")==pos(1,3)&&second.at("tooltip")=="Deduced type: long","interior hint tooltip changed");
    }
    const Json doc={{"text","auto"},{"version",3}};
    const Json facts={{"version",3},{"autoTypes",Json::array({{{"range",range(0,0,4)},{"type","int"}}})}};
    require(prepare_inlay_hints(doc,facts,{{"start",pos(0,0)},{"end",pos(1,0)}}).empty(),"final EOF semantics changed");
}
