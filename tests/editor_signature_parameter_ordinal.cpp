// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_from_facts.hpp"
#include <cassert>
using namespace cx; using namespace cx::editor;
int main(){
 const string text="transform(1,2.0)",uri="file:///signature.cpp";
 const Json where={{"start",offset_position(text,0)},{"end",offset_position(text,9)}};
 const Json lhs={{"position",0},{"name","lhs"},{"type",{{"spelling","int"}}}};
 const Json rhs={{"position",1},{"name","rhs"},{"type",{{"spelling","double"}}}};
 Json call={{"arityKnown",true},{"returnType",{{"spelling","long"}}},{"variadic",false},{"parameters",Json::array({rhs,lhs})}};
 Json raw={{"format","cx-editor-facts/1"},{"provider","cxc"},{"documents",{{uri,{{"version",1},{"sourceText",text},
    {"types",Json::array({{{"range",where},{"cx",{{"callContext",call}}}}})}}}}}};
 Json doc=normalize_facts(raw)["documents"][uri];
 auto result=[&]{return signature_from_facts(doc,text,0,"transform",1);};
 assert(result()["signatures"][0]["label"]=="long transform(int lhs, double rhs)");
 assert(result()["signatures"][0]["parameters"][1]["label"]=="double rhs" && result()["activeParameter"]==1);
 auto& parameters=doc["types"][0]["cx"]["callContext"]["parameters"];
 for(const Json value:Json::array({0,2,-1,1.0,true})){
    parameters=Json::array({lhs,rhs});
    parameters[1]["position"]=value;
    assert(result().is_null());
 }
 parameters=Json::array({lhs,rhs});parameters[1].erase("position");
 assert(result().is_null());
 parameters[0].erase("position");
 assert(result()["signatures"][0]["label"]=="long transform(int lhs, double rhs)");
 parameters=Json::array({lhs,rhs});parameters[1]["position"]=0;
 doc["types"][0]["declared"]={{"provider","cxc"},{"typeKindName","function"},
   {"elementSpelling","long"},{"parameterSpellings",Json::array({"int","double"})}};
 assert(result()["signatures"][0]["label"]=="long transform(int, double)");
}
