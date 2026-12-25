// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_from_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const string text="sum(1) + independent(2)";
 auto row=[&](const char* name,const char* type,const char* param){
    const auto at=text.find(name);
    return Json{{"range",{{"start",offset_position(text,at)},{"end",offset_position(text,at+string(name).size())}}},
       {"cx",{{"origin","cxc.editor-facts.v1"},{"observationKind","expression"},
           {"rangeMeaning","compiler-identifier-byte-range"},{"entity",{{"name",name}}},
           {"callContext",{{"arityKnown",true},{"variadic",false},{"returnType",{{"spelling",type}}},
              {"parameters",Json::array({{{"position",0},{"name",param},{"type",{{"spelling",type}}}}})}}}}}};
 };
 const auto a=row("sum","int","lhs"),b=row("sum","double","rhs"),c=row("independent","long","item");
 Json doc={{"types",Json::array({a,a,c})}};
 auto query=[&](const char* name){return signature_from_facts(doc,text,text.find(name),name,0);};
 auto result=query("sum");assert(result.at("signatures").size()==1&&result.at("signatures").at(0).at("label")=="int sum(int lhs)");
 doc["types"]=Json::array({a,b,a,c});
 assert(query("sum").is_null());
 assert(query("independent").at("signatures").at(0).at("label")=="long independent(long item)");
 doc["types"]=Json::array({b,a,c});
 assert(query("sum").is_null());
 const Json model={{"calls",Json::array({
    {{"begin",text.find('(')},{"end",text.find(')')},{"callee",0},{"symbol",0},{"commas",Json::array()}},
    {{"begin",text.find('(',text.find("independent"))},{"end",text.rfind(')')},{"callee",text.find("independent")},{"symbol",1},{"commas",Json::array()}}})},
    {"declarations",Json::array({
      {{"name","sum"},{"signature",{{"signatures",Json::array({{{"label","lexical sum(int)"},{"parameters",Json::array({{{"label","int"}}})}}})},{"activeSignature",0}}}},
      {{"name","independent"}}})}};
 auto projected=[&](const char* name,const Json* facts){return signature_help_for_model(model,facts,text,text.find('(',text.find(name))+1,Json::object());};
 assert(select_native_signature(doc,text,0,"sum",0).status==NativeSignatureStatus::conflicting);
 assert(projected("sum",&doc).is_null());
 doc["types"]=Json::array({a,b,c}); assert(projected("sum",&doc).is_null());
 assert(projected("independent",&doc).at("signatures").at(0).at("label")=="long independent(long item)");
 assert(projected("sum",nullptr).at("signatures").at(0).at("label")=="lexical sum(int)");
 const Json absent={{"types",Json::array()}};
 assert(select_native_signature(absent,text,0,"sum",0).status==NativeSignatureStatus::unavailable);
 assert(projected("sum",&absent)==projected("sum",nullptr));
 doc["types"]=Json::array({a,a,c});
 assert(projected("sum",&doc).at("signatures").at(0).at("label")=="int sum(int lhs)");
 // The incomplete observation is not a second complete selection.
 auto unknown=b;unknown["cx"]["callContext"]["arityKnown"]=false;
 doc["types"]=Json::array({a,unknown,c});assert(query("sum").at("signatures").size()==1);
 // The unrelated wider extent cannot establish exact same-callee conflict.
 auto broad=b;broad["range"]["end"]=offset_position(text,text.size());
 doc["types"]=Json::array({a,broad,c});assert(!query("sum").is_null());
}
