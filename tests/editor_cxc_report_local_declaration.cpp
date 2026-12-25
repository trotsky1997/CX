// SPDX-License-Identifier: Apache-2.0
#include "editor_document_highlights.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json row(int a,int b,int id,const string& unit,const string& name,const string& kind){
 return {{"range",{{"start",pos(a)},{"end",pos(b)}}},{"cx",{{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
    {"rangeMeaning","compiler-identifier-byte-range"},{"observationKind",kind},{"physicalRange",{{"file","/decl.cpp"},{"beginByte",a},{"endByte",b}}},
    {"entity",{{"identityScope","report"},{"reportUnit",unit},{"reportEntityId",id},{"name",name}}}}}};
}
int main(){
 const string uri="file:///decl.cpp",text="value value value";
 Session s;s.snapshot=5;s.documents[uri]={{"text",text},{"version",3}};
 const Json a=row(0,5,1,"one","value","declaration"),b=row(6,11,1,"one","value","expression"),c=row(12,17,1,"two","value","declaration");
 s.provider_facts=normalize_facts({{"format","cx-editor-facts/1"},{"provider","cxc"},{"snapshot",5},
   {"documents",{{uri,{{"version",3},{"sourceText",text},{"types",Json::array({a,b,c})}}}}}});
 const auto query=[&](int at){return native_report_document_declarations(s,uri,pos(at));};
 assert(query(6)==Json::array({{{"uri",uri},{"range",a["range"]}}}));
 assert(query(12)==Json::array({{{"uri",uri},{"range",c["range"]}}}));
 assert(!query(5));
 auto& d=s.provider_facts["documents"][uri];
 d["types"][0]["cx"]["observationKind"]="expression";
 assert(query(6) && query(6)->empty());
 d["types"][0]=a;
 d["types"].push_back(row(0,5,2,"one","value","declaration"));
 assert(query(6) && query(6)->empty());
 assert(query(0) && query(0)->empty());
 d["types"].erase(d["types"].end()-1);
 d["symbols"]=Json::array({{{"name","value"},{"range",a["range"]}}});
 assert(!query(6));
 d["symbols"]=Json::array();d["sourceText"]="different";
 assert(!query(6));
}
