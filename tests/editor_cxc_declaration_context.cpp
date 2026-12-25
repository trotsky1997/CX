// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_constraint_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/declaration.cpp";const auto uri=document_file_uri(file);const string text="int value;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
  {"types",Json::array({{{"id",1},{"spelling","int"},{"kind",1}}})},
  {"entities",Json::array({{{"id",2},{"name","value"},{"isVariable",true},{"isFunction",false},{"storageFlags",0},{"constexprState",0}}})},
  {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"entity",2},{"declared",1}}})}};
 auto install=[&](const Json& raw){s.provider_facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));};
 Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",{{"line",0},{"character",4}}},{"typeRole","declared"}};
 auto query=[&](){return native_context_query(s,params);};
 auto check=[&](){const auto r=query();assert(r.at("status")=="ok"&&r.at("satisfiability")=="unavailable");return r.at("contexts").at(0).at("declarationContext");};
 install(report);auto e=check();assert(e.at("storageFlags")==0&&e.at("constexprState")==0&&e.at("reportEntityId")==2&&e.at("reportTypeId")==1);
 assert(e.at("provenance").at("storageFlags")=="entities[].storageFlags");
 assert(!e.contains("storageDuration")&&!e.contains("constantEvaluated"));
 params["typeRole"]="computed";assert(query().at("status")=="unavailable");params["typeRole"]="declared";
 auto control=report;control["entities"][0].erase("storageFlags");control["entities"][0]["constexprState"]=2;install(control);e=check();assert(!e.contains("storageFlags")&&e.at("constexprState")==2);
 control["entities"][0]["constexprState"]=3;install(control);assert(query().at("status")=="unavailable");
 control=report;control["observations"][0]["kind"]="expression";install(control);assert(query().at("status")=="unavailable");
 control=report;auto duplicate=control["entities"][0];duplicate["storageFlags"]=1;control["entities"].push_back(duplicate);install(control);assert(query().at("status")=="unavailable");
 install(report);s.provider_facts["documents"][uri]["types"][0]["cx"]["declarationContext"]["reportEntityId"]=99;assert(query().at("status")=="unavailable");
}
