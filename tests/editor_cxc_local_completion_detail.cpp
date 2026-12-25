// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const string uri="file:///completion.cpp",text="auto value = 42;\n";
 Session s;s.snapshot=5;s.documents[uri]={{"version",3},{"text",text}};
 const auto local=local_document_facts(uri,s.documents[uri]);
 const auto declaration=local.at("declarations").at(0);
 const auto selection=declaration.at("selectionRange");
 const auto start=text.find("value");
 const Json typed={{"kind","cx.native-type/1"},{"provider","cxc"},{"reportUnit","unit"},{"reportTypeId",1},{"spelling","int"}};
 const Json row={{"range",selection},{"declared",typed},{"cx",{{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
  {"observationKind","declaration"},{"rangeMeaning","compiler-identifier-byte-range"},
  {"physicalRange",{{"file","/completion.cpp"},{"beginByte",start},{"endByte",start+5}}},
  {"entity",{{"identityScope","report"},{"reportUnit","unit"},{"reportEntityId",2},{"name","value"}}}}}};
 s.provider_facts=normalize_facts({{"format","cx-editor-facts/1"},{"provider","cxc"},{"snapshot",5},
   {"documents",{{uri,{{"version",3},{"sourceText",text},{"types",Json::array({row})}}}}}});
 const Json item={{"label","value"},{"detail",declaration.at("detail")},{"kind",6},
  {"textEdit",{{"range",selection},{"newText","value"}}},{"data",{{"provider","cxlsp-source"},{"version",3}}}};
 auto enriched=item;
 assert(enrich_local_completion_detail(s,uri,declaration,enriched));
 assert(enriched["detail"]==item["detail"].get<string>()+" (CXC type: int)");
 enriched["detail"]=item["detail"];assert(enriched==item);
 auto& facts=s.provider_facts["documents"][uri];
 auto different=row;different["declared"]["spelling"]="double";different["declared"]["reportTypeId"]=3;
 facts["types"].push_back(different);enriched=item;
 assert(!enrich_local_completion_detail(s,uri,declaration,enriched) && enriched==item);
 facts["types"].erase(facts["types"].end()-1);
 facts["sourceText"]="different";assert(!enrich_local_completion_detail(s,uri,declaration,enriched));
 facts["sourceText"]=text;facts["types"][0]["cx"]["rangeMeaning"]="compiler-source-point";
 assert(!enrich_local_completion_detail(s,uri,declaration,enriched));
 facts["types"][0]=row;enriched["data"]["identity"]={{"provider","other"},{"id","stable"}};
 assert(!enrich_local_completion_detail(s,uri,declaration,enriched));
}
