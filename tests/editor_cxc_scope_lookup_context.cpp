// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_constraint_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/scope.cpp";const auto uri=document_file_uri(file);const string text="int x;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 const Json row={{"file",u8(file)},{"line",1},{"column",5},{"extent","point"},{"scopeId",0},{"name","x"},{"state","unsupported"},{"resolvedScopeId",0},{"matchCount",0},{"unsupportedFlags",8}};
 Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(file)},{"types",Json::array()},{"observations",Json::array()},
    {"scopeLookups",{{"requested","cpu"},{"device","cpu"},{"status","computed"},{"rows",Json::array({row})}}}};
 auto install=[&](const Json& raw){s.provider_facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));};
 Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",{{"line",0},{"character",4}}}};
 auto query=[&](){return native_context_query(s,params);};
 install(report);auto answer=query();assert(answer.at("status")=="ok"&&answer.at("satisfiability")=="unavailable");
 auto item=answer.at("contexts").at(0);assert(item.at("typeId").is_null()&&item.at("range").at("start")==item.at("range").at("end"));
 assert(item.at("scopeLookupContext").at("record")==row&&item.at("scopeLookupContext").at("status")=="computed");
 params["typeRole"]="declared";assert(query().at("status")=="unavailable");params.erase("typeRole");
 params["position"]["character"]=5;assert(query().at("status")=="unavailable");params["position"]["character"]=4;
 auto bad=report;bad["scopeLookups"]["status"]="failed";install(bad);assert(query().at("status")=="unavailable");
 bad=report;bad["scopeLookups"]["rows"][0]["scopeId"]=-1;install(bad);assert(query().at("status")=="unavailable");
 bad=report;bad["scopeLookups"]["rows"][0]["extent"]="byte-range";install(bad);assert(query().at("status")=="unavailable");
 bad=report;bad["scopeLookups"]["rows"][0]["state"]="unknown";install(bad);assert(query().at("contexts").at(0).at("scopeLookupContext").at("record").at("state")=="unknown");
 install(report);s.provider_facts["documents"][uri]["nativeContexts"][0]["range"]["end"]["character"]=5;assert(query().at("status")=="unavailable");
 install(report);s.provider_facts["documents"][uri]["nativeContexts"][0]["scopeLookupContext"]["sourceVersion"]=9;assert(query().at("status")=="unavailable");
 install(report);s.documents[uri]["text"]="changed";assert(query().at("status")=="unavailable");
}
