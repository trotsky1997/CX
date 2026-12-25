// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_implementation_targets.hpp"
#include <stdexcept>
namespace exact_navigation_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string a="file:///workspace/a.cpp",b="file:///workspace/b.cpp";
inline Json pos(int ch){return {{"line",0},{"character",ch}};}
inline Json range(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
inline Json identity(const char* kind,const char* id){return {{"provider","fixture"},{"kind",kind},{"id",id}};}
inline Json location(const string& uri,int start,int end,const Json& id){return {{"uri",uri},{"range",range(start,end)},{"identity",id}};}
inline Session session(Json source_version=3,Json target_version=7) {
    Session s;s.snapshot=12;
    s.documents[a]={{"version",3},{"text","😀 f"}};
    s.documents[b]={{"version",7},{"text","impl Type"}};
    const auto first=identity("entity","f(int)"),impl=identity("declaration","impl"),type=identity("type","T");
    const Json nav={{"snapshot",12},{"documents",{
        {a,{{"version",source_version},{"sourceText","😀 f"}}},
        {b,{{"version",target_version},{"sourceText","impl Type"}}}}},
        {"occurrences",Json::array({location(a,3,4,first)})},
        {"targets",Json::array({location(b,0,4,impl),location(b,5,9,type)})},
        {"relations",Json::array({
            {{"source",first},{"method","implementation"},{"targets",Json::array({impl})},{"complete",true}},
            {{"source",first},{"method","typeDefinition"},{"targets",Json::array({type})},{"complete",true}}})}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",Json::object()},{"implementationNavigation",nav}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json request(Session& s,const string& method,Json version=nullptr){
    Json params={{"textDocument",{{"uri",a}}},{"position",pos(3)}};
    if(!version.is_null())params["textDocument"]["version"]=version;
    try{return Json{{"locations",lsp_implementation_targets(s,"textDocument/"+method,params)}};}
    catch(const RpcFault& fault){return Json{{"error",fault.code}};}
}
inline Json expected(const string& method){
    return {{"locations",Json::array({{{"uri",b},{"range",method=="implementation"?range(0,4):range(5,9)}}})}};
}
}
