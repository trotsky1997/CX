// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_inlay_hints.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int l,int c){return {{"line",l},{"character",c}};}
int main(){
 const Path file="/tmp/point-inlay-unit.cpp";
 const auto uri=document_file_uri(file);
 const string text="/*\xf0\x9f\x98\x80*/ auto value=1;\r\n";
 const auto at=text.find("value");
 Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit","point-unit"},
 {"types",Json::array()},{"observations",Json::array()},
 {"inlayObservations",Json::array({{{"file",u8(file)},{"line",1},{"column",at+1},{"kind","auto"},{"name","value"},{"type","int"}}})}};
 Session s;s.snapshot=8;s.documents[uri]={{"version",3},{"text",text}};
 s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,8));
 const auto p=offset_position(text,at);
 const auto& row=s.provider_facts.at("documents").at(uri).at("autoTypes").at(0);
 assert(row.at("range").at("start")==p && row.at("range").at("end")==p && row.at("inlayPoint")==true);
 const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",pos(0,0)},{"end",pos(1,0)}}}};
 s.client_capabilities["textDocument"]["inlayHint"]["resolveSupport"]["properties"]=Json::array({"tooltip"});
 auto hints=inlay_hints(s,params);
 assert(hints.size()==1 && hints[0]["position"]==p && hints[0]["label"]==": int");
 assert(resolve_inlay_hint(s,hints[0])["tooltip"]=="Deduced type: int");
 auto& facts=s.provider_facts["documents"][uri];
 facts["autoTypes"][0].erase("inlayPoint");
 assert(inlay_hints(s,params).empty());
 facts["autoTypes"][0]["inlayPoint"]=true;
 facts.erase("sourceText");
 assert(inlay_hints(s,params).empty());
 facts["sourceText"]=text;
 facts["autoTypes"][0]["inlayPoint"]=1;
 assert(inlay_hints(s,params).empty());
 facts["autoTypes"][0]["inlayPoint"]=true;
 facts["types"]=facts["autoTypes"];
 facts["types"][0]["kind"]="auto";
 facts["autoTypes"]=Json::array();
 assert(inlay_hints(s,params).empty());
}
