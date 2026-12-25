// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_document_links.hpp"
#include <stdexcept>
namespace link_binding_fixture{
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string uri="file:///workspace/links.cpp",text="/*😀*/ link\n";
inline Json pos(int line,int ch){return {{"line",line},{"character",ch}};}
inline Json range(int line,int start,int end){return {{"start",pos(line,start)},{"end",pos(line,end)}};}
inline Json request(Json version=nullptr){
    Json params={{"textDocument",{{"uri",uri}}}};
    if(!version.is_null())params["textDocument"]["version"]=version;
    return params;
}
inline Session session(const string& state){
    Session s;s.snapshot=12;
    s.documents[uri]={{"version",3},{"text",text},{"languageId","cpp"}};
    Json document={{"version",3},{"sourceText",text},{"language","cpp"},
        {"links",Json::array({{{"range",range(0,7,11)},{"target","file:///workspace/eager.hpp"}},
                             {{"range",range(0,7,11)},{"targetKey","deferred"}}})},
        {"linkTargets",{{"deferred","file:///workspace/deferred.hpp"}}}};
    if(state=="missing-text")document.erase("sourceText");
    if(state=="old-text")document["sourceText"]="/*😀*/ else\n";
    Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",{{uri,document}}}};
    if(state=="missing-snapshot")raw.erase("snapshot");
    s.provider_facts=normalize_facts(raw);
    if(state=="float-snapshot")s.provider_facts["snapshot"]=12.0;
    return s;
}
inline Json query(Session& s,Json version=nullptr){
    try{return {{"result",native_document_links(s,request(version))}};}
    catch(const RpcFault& fault){return {{"error",fault.code}};}
}
inline Json resolve(Session& s,Json item){
    try{return {{"result",resolve_document_link(s,item)}};}
    catch(const RpcFault& fault){return {{"error",fault.code}};}
}
}
