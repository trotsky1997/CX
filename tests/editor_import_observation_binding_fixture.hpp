// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_import_code_action.hpp"
#include <stdexcept>
namespace import_observation_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string uri="file:///workspace/main.cpp",text="int run(){ List; }\n";
inline Json pos(int line,int ch){return {{"line",line},{"character",ch}};}
inline const Json range={{"start",pos(0,11)},{"end",pos(0,15)}};
inline Json row(const char* name){
    return {{"range",range},{"origin",{{"kind","header"},{"name",name},{"style","angle"}}}};
}
inline Session session(){
    Session s;s.snapshot=12;
    s.documents[uri]={{"text",text},{"version",3},{"languageId","cpp"}};
    s.configuration={{"cxlsp",{{"target","cpu"},{"profile","debug"}}}};
    auto anchored=row("anchored.hpp");anchored["uri"]="file://localhost/workspace/main.cpp";
    anchored["version"]=3;anchored["sourceText"]=text;
    anchored["context"]={{"target","cpu"},{"profile","debug"}};
    auto wrong_uri=row("wrong-uri.hpp");wrong_uri["uri"]="file:///workspace/else.cpp";
    auto stale_version=row("stale.hpp");stale_version["version"]=2;
    auto float_version=row("float.hpp");float_version["version"]=3.0;
    auto old_text=row("old-text.hpp");old_text["sourceText"]="Else\n";
    auto other_target=row("other-target.hpp");other_target["context"]={{"target","gpu"}};
    auto other_profile=row("other-profile.hpp");other_profile["context"]={{"profile","release"}};
    auto bad_context=row("bad-context.hpp");bad_context["context"]=false;
    auto bad_target=row("bad-target.hpp");bad_target["context"]={{"target",3}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",{{uri,{{"version",3},{"sourceText",text},{"language","cpp"},
            {"unresolvedSymbols",Json::array({row("legacy.hpp"),anchored,wrong_uri,stale_version,
                float_version,old_text,other_target,other_profile,bad_context,bad_target})}}}}}};
    s.provider_facts=normalize_facts(raw);return s;
}
inline Json project(Session& s,bool versioned){
    s.client_capabilities["workspace"]["workspaceEdit"]["documentChanges"]=versioned;
    return editor_import_code_actions(s,{{"textDocument",{{"uri",uri}}},{"range",range},
        {"context",{{"diagnostics",Json::array()},{"only",Json::array({"quickfix"})}}}});
}
inline Json edit(const string& header,bool versioned) {
    Json edits=Json::array({{{"range",{{"start",pos(0,0)},{"end",pos(0,0)}}},{"newText","#include <"+header+">\n"}}});
    return versioned?Json{{"documentChanges",Json::array({{{"textDocument",{{"uri",uri},{"version",3}}},{"edits",edits}}})}}:Json{{"changes",{{uri,edits}}}};
}
inline void check(const Json& result,const Strings& headers,bool versioned){
    require(result.size()==headers.size(),"unexpected import proposal count");
    for(std::size_t i=0;i<headers.size();++i){
        require(result[i]["title"]=="Include header "+headers[i]+" for unresolved symbol","origin identity mismatch");
        require(result[i]["kind"]=="quickfix"&&result[i]["edit"]==edit(headers[i],versioned),"exact edit mismatch");
    }
}
}
