// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_conversion_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/conversion.cpp";const auto uri=document_file_uri(file);
 const string text="int input;";
 Session session;session.snapshot=7;session.root=file.parent_path();session.documents={{uri,{{"version",1},{"text",text}}}};
 Json obs={{"file",u8(file)},{"line",1},{"column",5},{"kind","expression"},{"computed",1},{"declared",nullptr},{"expected",nullptr},{"conversion",{{"kind","integer-range-exclusion"},{"destination",2}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","int"},{"kind","integer"}},{{"id",2},{"spelling","char"},{"kind","integer"}}})},{"observations",Json::array({obs})}};
 auto install=[&](const Json& raw){session.provider_facts=normalize_facts(cxc_type_facts(raw,session.documents,7,session.root));};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",{{"line",0},{"character",4}}}};
 auto query=[&](){return native_conversion_query(session,params);};
 install(report);auto answer=query();assert(answer.at("status")=="ok"&&answer.at("conversionStatus")=="recorded");
 const auto relation=answer.at("materials").at(0).at("conversions").at(0);
 assert(relation.at("kind")=="integer-range-exclusion"&&relation.at("sourceTypeId")==1&&relation.at("destinationTypeId")==2);
 assert(relation.at("sourceType").at("spelling")=="int"&&relation.at("destinationType").at("spelling")=="char");
 assert(answer.at("materials").at(0).at("expected").is_null());
 assert(answer.at("materials").at(0).at("reportUnit")==u8(file)&&answer.at("materials").at(0).at("typeId")==1);
 assert(session.provider_facts.at("documents").at(uri).at("diagnostics").size()==1);
 auto control=report;control["observations"][0]["conversion"]["kind"]="unknown";install(control);
 assert(query().at("conversionStatus")=="unavailable");
 control=report;control["observations"][0]["conversion"]["destination"]=99;install(control);
 assert(query().at("conversionStatus")=="unavailable"&&query().at("materials").at(0).at("computed").at("spelling")=="int");
 control=report;control["observations"][0].erase("conversion");control["observations"][0]["expected"]=2;install(control);
 assert(query().at("conversionStatus")=="unavailable");
 install(report);session.provider_facts["documents"][uri]["types"][0]["cx"]["conversion"]["destinationType"]["reportUnit"]="foreign";
 assert(query().at("conversionStatus")=="unavailable");
 install(report);session.documents[uri]["version"]=2;assert(query().at("status")=="stale");
}
