// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_constraint_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/exception.cpp";const auto uri=document_file_uri(file);const string text="void f() {}";
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 const Json obs={{"file",u8(file)},{"line",1},{"column",6},{"kind","declaration"},{"entity",2},{"declared",1},{"declaredNoexcept",true}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","function returning void"},{"kind",10},{"typeKindName","function"}}})},
   {"entities",Json::array({{{"id",2},{"name","f"},{"isFunction",true},{"isVariable",false}}})},{"observations",Json::array({obs})}};
 auto install=[&](const Json& raw){s.provider_facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));};
 Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",{{"line",0},{"character",5}}},{"typeRole","declared"}};
 auto query=[&](){return native_context_query(s,params);};
 auto check=[&](bool value){const auto result=query();assert(result.at("status")=="ok"&&result.at("satisfiability")=="unavailable");const auto e=result.at("contexts").at(0).at("exceptionContext");assert(e.at("declaredNoexcept")==value&&e.at("reportUnit")==u8(file)&&e.at("reportEntityId")==2&&e.at("reportTypeId")==1);};
 install(report);check(true);
 params.erase("typeRole");check(true);
 params["typeRole"]="computed";assert(query().at("status")=="unavailable");
 params["typeRole"]="declared";
 auto control=report;control["observations"][0]["declaredNoexcept"]=false;install(control);check(false);
 control=report;control["observations"][0]["declaredNoexcept"]="true";install(control);assert(query().at("status")=="unavailable");
 control=report;control["observations"][0].erase("declaredNoexcept");control["entities"][0]["noexceptState"]=2;
 control["types"][0]["typeAttributes"]={{"noexceptKind","nonthrowing"}};install(control);
 auto distinct=query().at("contexts").at(0).at("exceptionContext");
 assert(!distinct.contains("declaredNoexcept")&&distinct.at("entityNoexceptState")==2&&distinct.at("typeNoexceptKind")=="nonthrowing");
 assert(distinct.at("provenance").at("entityNoexceptState")=="entities[].noexceptState");
 assert(distinct.at("provenance").at("typeNoexceptKind")=="types[].typeAttributes.noexceptKind");
 control=report;control["observations"][0]["kind"]="expression";install(control);assert(query().at("status")=="unavailable");
 control=report;control["entities"][0]["isFunction"]=false;install(control);assert(query().at("status")=="unavailable");
 install(report);s.provider_facts["documents"][uri]["types"][0]["cx"]["exceptionContext"]["reportEntityId"]=99;
 assert(query().at("status")=="unavailable");
 install(report);s.documents[uri]["version"]=2;bool stale=false;try{(void)query();}catch(const RpcFault& e){stale=e.code==-32802;}assert(stale);
}
