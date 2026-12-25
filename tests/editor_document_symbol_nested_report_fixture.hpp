// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_hierarchical_symbols.hpp"
#include <stdexcept>
namespace nested_symbol_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const string uri="file:///symbols.cpp";
inline const string text="namespace N {\r\nclass C {\r\n/*😀*/ int m;\r\n};\r\n}\r\n";
inline Json pos(int line,int ch){return {{"line",line},{"character",ch}};}
inline Json range(int sl,int sc,int el,int ec){return {{"start",pos(sl,sc)},{"end",pos(el,ec)}};}
inline Json symbol(const char* id,const char* name,int kind,Json extent,Json selection){
    return {{"id",id},{"name",name},{"kind",kind},{"range",extent},{"selectionRange",selection}};
}
inline Session session(const string& mode){
    Session s;s.snapshot=12;
    s.documents[uri]={{"version",7},{"text",text}};
    auto member=symbol("m","m",8,range(2,0,2,13),range(2,11,2,12));
    auto klass=symbol("c","C",5,range(1,0,3,2),range(1,6,1,7));
    auto name_space=symbol("n","N",3,range(0,0,4,1),range(0,10,0,11));
    if(mode=="matching")member["parentId"]="c";
    if(mode=="conflict")member["parentId"]="n";
    if(mode=="null-parent")member["parentId"]=nullptr;
    if(mode=="stale-parent")klass["version"]=6;
    if(mode=="missing-id")klass.erase("id");
    if(mode=="outside")member["range"]=range(0,0,2,13);
    klass["children"]=Json::array({member});
    name_space["children"]=Json::array({klass});
    auto rows=Json::array({name_space});
    if(mode=="duplicate")rows.push_back(member);
    if(mode=="flat-child"){
        klass.erase("children");name_space["children"]=Json::array({klass});
        member["parentId"]="c";rows=Json::array({name_space,member});
    }
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",12},
        {"documents",{{uri,{{"version",7},{"sourceText",text},{"language","cpp"},{"symbols",rows}}}}}};
    s.provider_facts=normalize_facts(raw);return s;
}
inline Json projected(Session& s,bool hierarchy){
    s.client_capabilities["textDocument"]["documentSymbol"]["hierarchicalDocumentSymbolSupport"]=hierarchy;
    return native_document_symbols(s,{{"textDocument",{{"uri",uri}}}});
}
inline int expected_count(const string& mode){
    if(mode=="stale-parent"||mode=="missing-id")return 1;
    if(mode=="conflict"||mode=="null-parent"||mode=="outside"||mode=="duplicate")return 2;
    return 3;
}
inline void check(const Json& r,const string& mode,bool hierarchy){
    int count=expected_count(mode);
    if(hierarchy){
        require(r.size()==1&&r[0]["name"]=="N","root projection mismatch");
        require(r[0].contains("children")== (count>=2),"class presence mismatch");
        if(count>=2){
            const auto& c=r[0]["children"][0];require(c["name"]=="C"&&c.contains("children")== (count==3),"class relation mismatch");
            if(count==3)require(c["children"][0]["name"]=="m"&&c["children"][0]["selectionRange"]==range(2,11,2,12),"member exact selection missing");
        }
    }else{
        require(r.size()==static_cast<std::size_t>(count)&&r[0]["name"]=="N","flat order/count mismatch");
        if(count>=2)require(r[1]["name"]=="C"&&r[1]["containerName"]=="N","flat explicit class parent");
        if(count==3)require(r[2]["name"]=="m"&&r[2]["containerName"]=="C","flat explicit member parent");
    }
}
}
