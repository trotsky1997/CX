// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_rename.hpp"
#include "editor_document_highlights.hpp"
#include <stdexcept>
namespace rename_incomplete_fixture{
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string a="file:///workspace/main.cpp",b="file:///workspace/use.cpp",g="file:///workspace/use.generated.cpp";
inline Json pos(int line,int ch){return {{"line",line},{"character",ch}};}
inline Json range(int line,int start,int end){return {{"start",pos(line,start)},{"end",pos(line,end)}};}
inline Json identity(const char* id){return {{"provider","fixture"},{"id",id}};}
inline Session session(const string& scope){
    Session s;s.snapshot=12;
    s.documents[a]={{"version",3},{"text","/*😀*/ int value;\nint other;"}};
    s.documents[b]={{"version",7},{"text","value"}};
    auto reference=Json{{"uri",b},{"version",7},{"range",range(0,0,5)}};
    if(scope=="closed")s.documents.erase(b);
    if(scope=="stale")reference["version"]=6;
    if(scope=="out-of-range")reference["range"]=range(0,0,6);
    if(scope=="unmapped")reference["uri"]=g;
    auto value=Json{{"name","value"},{"kind",13},{"range",range(0,7,17)},
        {"selectionRange",range(0,11,16)},{"identity",identity("value")},
        {"references",Json::array({reference})}};
    auto other=Json{{"name","other"},{"kind",13},{"range",range(1,0,10)},
        {"selectionRange",range(1,4,9)},{"identity",identity("other")}};
    if(scope=="duplicate")value["references"].push_back(reference);
    if(scope=="other-incomplete")other["references"]=Json::array({{{"uri","file:///other.cpp"},{"version",3},{"range",range(0,0,5)}}});
    Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",{{a,{{"version",3},{"sourceText",s.documents[a]["text"]},{"language","cpp"},
            {"symbols",Json::array({value,other})}}}}}};
    if(scope=="unmapped"){
        raw["sourceMaps"]=Json::array({{{"generatedUri",g},{"generatedRange",range(0,10,15)},
            {"originalUri",b},{"originalRange",range(0,0,5)}}});
    }
    s.provider_facts=normalize_facts(raw);s.facts=s.provider_facts;return s;
}
inline Json params(){return {{"textDocument",{{"uri",a}}},{"position",pos(0,11)}};}
inline Json prepared(Session& s){return typed_symbol_rename(s,params(),true);}
inline Json renamed(Session& s){auto request=params();request["newName"]="replacement";return typed_symbol_rename(s,request,false);}
inline Json highlights(Session& s){return typed_document_highlight(s,params());}
inline bool valid(const string& mode){return mode=="valid"||mode=="duplicate"||mode=="other-incomplete";}
inline void check(Session& s,const string& mode){
    auto prepare=prepared(s),rename=renamed(s),highlight=highlights(s);
    require(highlight.size()==1&&highlight[0]["range"]==range(0,11,16),"valid local highlight lost");
    if(!valid(mode))require(prepare.is_null()&&rename.is_null(),"partial compiler rename offered");
    else{
        require(prepare==Json{{"range",range(0,11,16)},{"placeholder","value"}},"valid prepare lost");
        const auto& changes=rename.at("documentChanges");
        require(changes.size()==2&&changes[0]["textDocument"]==Json{{"uri",a},{"version",3}}&&
            changes[1]["textDocument"]==Json{{"uri",b},{"version",7}},"exact owner/version");
        require(changes[0]["edits"]==Json::array({{{"range",range(0,11,16)},{"newText","replacement"}}})&&
            changes[1]["edits"]==Json::array({{{"range",range(0,0,5)},{"newText","replacement"}}}),"exact duplicate-free edits");
    }
}
}
