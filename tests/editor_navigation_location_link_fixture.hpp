// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_implementation_targets.hpp"
#include <stdexcept>
namespace navigation_link_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string a="file:///workspace/a.cpp",b="file:///workspace/b.cpp";
inline Json pos(int line,int ch){return {{"line",line},{"character",ch}};}
inline Json range(int line,int a,int b){return {{"start",pos(line,a)},{"end",pos(line,b)}};}
inline Json identity(const char* kind,const char* id){return {{"provider","fixture"},{"kind",kind},{"id",id}};}
inline Json located(const string& uri,Json range,const Json& id){return {{"uri",uri},{"range",range},{"identity",id}};}
inline Session session(const string& scope) {
    Session s;s.snapshot=12;
    s.documents[a]={{"version",3},{"text","😀 f"}};
    s.documents[b]={{"version",7},{"text","void impl();\nstruct Type{};"}};
    const auto first=identity("entity","f(int)"),impl=identity("declaration","impl"),type=identity("type","T"),other=identity("declaration","other");
    auto implementation=located(b,range(0,0,12),impl);
    implementation["selectionRange"]=range(0,5,9);
    auto type_definition=located(b,range(1,0,14),type);
    type_definition["selectionRange"]=range(1,7,11);
    Json targets=Json::array({implementation,type_definition});
    Json impl_ids=Json::array({impl});
    if(scope=="missing")targets[0].erase("selectionRange");
    if(scope=="outside")targets[0]["selectionRange"]=range(1,7,11);
    if(scope=="conflict"){
        auto duplicate=implementation;duplicate["selectionRange"]=range(0,0,4);targets.push_back(duplicate);
    }
    if(scope=="duplicate")targets.push_back(implementation);
    if(scope=="mixed"){
        targets.push_back(located(b,range(1,0,14),other));impl_ids.push_back(other);
    }
    const Json nav={{"snapshot",12},{"documents",{
        {a,{{"version",3},{"sourceText","😀 f"}}},
        {b,{{"version",7},{"sourceText","void impl();\nstruct Type{};"}}}}},
        {"occurrences",Json::array({located(a,range(0,3,4),first)})},
        {"targets",targets},
        {"relations",Json::array({
            {{"source",first},{"method","implementation"},{"targets",impl_ids},{"complete",true}},
            {{"source",first},{"method","typeDefinition"},{"targets",Json::array({type})},{"complete",true}}})}};
    s.provider_facts=normalize_facts(Json{{"format","cx-editor-facts/1"},{"provider","fixture"},
        {"snapshot",12},{"documents",Json::object()},{"implementationNavigation",nav}});
    return s;
}
inline Json request(Session& s,const string& method,Json support){
    auto& caps=s.client_capabilities["textDocument"][method];
    caps=Json::object();
    if(!support.is_null())caps["linkSupport"]=support;
    return lsp_implementation_targets(s,"textDocument/"+method,
        {{"textDocument",{{"uri",a}}},{"position",pos(0,3)}});
}
inline Json expected(const string& method,bool link,bool mixed=false){
    const Json full=method=="implementation"?range(0,0,12):range(1,0,14);
    const Json selection=method=="implementation"?range(0,5,9):range(1,7,11);
    if(link)return Json::array({{{"targetUri",b},{"targetRange",full},{"targetSelectionRange",selection}}});
    auto rows=Json::array({{{"uri",b},{"range",full}}});
    if(mixed)rows.push_back({{"uri",b},{"range",range(1,0,14)}});
    return rows;
}
}
