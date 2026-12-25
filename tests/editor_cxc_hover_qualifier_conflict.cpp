// SPDX-License-Identifier: Apache-2.0
#include "editor_type_fact_hover.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const string uri="file:///fixture.cpp",text="void f(); void other();";
 const auto at=offset_position(text,5),end=offset_position(text,6);
 auto row=[&](int c,int n){
   const Json entity={{"reportUnit","unit-a"},{"reportEntityId",1},{"name","f"},{"isFunction",true},{"isVariable",false},{"constexprState",c},{"noexceptState",n}};
   const Json metadata={{"origin","cxc.editor-facts.v1"},{"rangeMeaning","compiler-identifier-byte-range"},{"observationKind","declaration"},{"entity",entity}};
   return Json{{"range",{{"start",at},{"end",end}}},{"declared",{{"spelling","function"}}},{"cx",metadata}};
 };
 const auto a=row(2,2),b=row(1,1),unknown=row(0,0);
 Json facts={{"documents",{{uri,{{"version",1},{"sourceText",text},{"types",Json::array({a})}}}}}};
 const Json caps={{"textDocument",{{"hover",{{"contentFormat",Json::array({"plaintext"})}}}}}};
 auto query=[&](){return type_fact_hover(facts,uri,at,caps).at("contents").at("value").get<string>();};
 auto set=[&](Json rows){facts["documents"][uri]["types"]=std::move(rows);};
 auto result=query();assert(result.find("Declaration: constexpr")!=string::npos&&result.find("Exception specification: noexcept")!=string::npos);
 for(const auto& rows:{Json::array({a,b}),Json::array({b,a}),Json::array({a,b,a})}){
   set(rows);result=query();
   assert(result.find("Declaration: constexpr differs across compiler contexts")!=string::npos);
   assert(result.find("Exception specification: noexcept differs across compiler contexts")!=string::npos);
   assert(result.find("Declaration: constexpr\n")==string::npos&&result.find("Exception specification: noexcept\n")==string::npos);
 }
 set(Json::array({a,unknown}));assert(query().find("differs across")==string::npos);
 auto distinct=b;distinct["range"]["end"]=offset_position(text,7);set(Json::array({a,distinct}));assert(query().find("differs across")==string::npos);
 auto only_const=b;only_const["cx"]["entity"]["noexceptState"]=2;set(Json::array({a,only_const}));
 assert(query().find("constexpr differs across")!=string::npos&&query().find("noexcept differs across")==string::npos);
 auto legacy=b;legacy["cx"].erase("origin");set(Json::array({a,legacy}));assert(query().find("differs across")==string::npos);
}
