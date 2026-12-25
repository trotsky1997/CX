// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_rename.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json row(int a,int b,int id,const string& unit,const string& name){
 return {{"range",{{"start",pos(a)},{"end",pos(b)}}},{"cx",{{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
    {"rangeMeaning","compiler-identifier-byte-range"},{"physicalRange",{{"file","/highlight.cpp"},{"beginByte",a},{"endByte",b}}},
    {"entity",{{"identityScope","report"},{"reportUnit",unit},{"reportEntityId",id},{"name",name}}}}}};
}
int main(){
 const string uri="file:///highlight.cpp",text="value value other";
 Session s;s.snapshot=5;s.documents[uri]={{"text",text},{"version",3}};
 const Json a=row(0,5,1,"a","value"), b=row(6,11,1,"a","value"), c=row(12,17,1,"b","other");
 s.provider_facts=normalize_facts({{"format","cx-editor-facts/1"},{"provider","cxc"},{"snapshot",5},
    {"documents",{{uri,{{"version",3},{"sourceText",text},{"types",Json::array({a,b,c})}}}}}});
 auto p=[&](int at){return Json{{"textDocument",{{"uri",uri}}},{"position",pos(at)}};};
 const auto hints=typed_document_highlight(s,p(0));
 assert(hints.size()==2 && hints[0]["range"]==a["range"] && hints[1]["range"]==b["range"]);
 assert(hints[0]["kind"]==1 && hints[1]["kind"]==1 && typed_document_highlight(s,p(12)).size()==1);
 assert(typed_symbol_rename(s,p(0),true).is_null());
 auto& facts=s.provider_facts["documents"][uri];
 facts["types"].push_back(row(6,11,2,"a","value"));
 assert(typed_document_highlight(s,p(6)).empty());
 assert(typed_document_highlight(s,p(0)).size()==1);
 facts["types"].erase(facts["types"].end()-1);
 facts["sourceText"]="different";
 assert(typed_document_highlight(s,p(0)).empty());
 facts["sourceText"]=text;
 facts["symbols"]=Json::array({{{"name","unrelated"},{"range",c["range"]}}});
 assert(typed_document_highlight(s,p(0)).empty());
}
