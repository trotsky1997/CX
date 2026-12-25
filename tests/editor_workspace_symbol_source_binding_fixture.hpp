// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_workspace_symbol_resolve.hpp"
#include <stdexcept>
namespace workspace_symbol_source_fixture{
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string uri="file:///workspace/symbols.cpp",text="/*😀*/ int run();";
inline Json pos(int ch){return {{"line",0},{"character",ch}};}
inline Json range(int start,int end){return {{"start",pos(start)},{"end",pos(end)}};}
inline const Json identity={{"provider","fixture"},{"id","run:1"}};
inline const Json row={{"name","run"},{"kind",12},{"location",{{"uri",uri},{"range",range(7,17)}}}};
inline Session session(const string& state){
    Session s;s.snapshot=12;
    s.documents[uri]={{"version",3},{"text",text},{"languageId","cpp"}};
    Json document={{"version",3},{"sourceText",text},{"language","cpp"},
        {"symbols",Json::array({{{"name","run"},{"kind",12},{"range",range(7,17)},
            {"selectionRange",range(11,14)},{"identity",identity}}})}};
    if(state=="missing-text")document.erase("sourceText");
    if(state=="old-text")document["sourceText"]="/*😀*/ int fun();";
    Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",{{uri,document}}}};
    if(state=="missing-snapshot")raw.erase("snapshot");
    s.provider_facts=normalize_facts(raw);
    if(state=="float-snapshot")s.provider_facts["snapshot"]=12.0;
    return s;
}
inline Json project(Session& s,bool lazy){
    s.client_capabilities["workspace"]["symbol"]["resolveSupport"]={{"properties",lazy?Json::array({"location.range"}):Json::array()}};
    return bind_workspace_symbol_locations(s,Json::array({row}));
}
inline Json resolve(Session& s,Json item){
    try{return {{"result",resolve_workspace_symbol(s,item)}};}
    catch(const RpcFault& fault){return {{"error",fault.code}};}
}
}
