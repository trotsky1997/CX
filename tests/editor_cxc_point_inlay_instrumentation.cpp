// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_inlay_hints.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected source and actual CXC report paths");
 const Path source=path(argv[1]);
 std::ifstream input(source,std::ios::binary);std::ostringstream buffer;buffer<<input.rdbuf();const string text=buffer.str();
 std::ifstream report_file(argv[2]);Json report;report_file>>report;
 const auto uri=document_file_uri(source);
 const auto& observations=report.at("inlayObservations");
 if(observations.empty())throw std::runtime_error("actual CXC emitted no dedicated inlay observations");
 Session s;s.snapshot=9;s.documents[uri]={{"version",7},{"text",text}};
 s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,9,source.parent_path()));
 const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",0}}},{"end",offset_position(text,text.size())}}}};
 auto& d=s.provider_facts["documents"][uri];
 const auto original=d;
 s.client_capabilities["textDocument"]["inlayHint"]["resolveSupport"]["properties"]=Json::array({"tooltip"});
 auto observed=observations.at(0);
 if(observations.size()!=1 || observed.at("name")!="value" || observed.at("type")!="int")
    throw std::runtime_error("unexpected actual native auto observations");
 const auto point=d.at("autoTypes").at(0);
 if(point.at("range").at("start")!=point.at("range").at("end") || point.at("inlayPoint")!=true)
    throw std::runtime_error("actual native point not preserved");
 const auto at=point.at("range").at("start");
 if(observed.at("line")!=1 || observed.at("column").get<std::size_t>()!=text.find("value")+1 ||
    at!=offset_position(text,text.find("value")))
    throw std::runtime_error("native source coordinate mismatch");
 for(const string state:{"bound","point_marker_missing","source_mismatch","rebound"}){
   d=original;
   if(state=="point_marker_missing")d["autoTypes"][0].erase("inlayPoint");
   if(state=="source_mismatch")d["sourceText"]="different";
   const auto hints=inlay_hints(s,params);
   Json match=Json::array(), resolved=Json::array();
   for(const auto& hint:hints){if(hint.at("position")==at && hint.at("label")==": int"){
       match.push_back(hint);
       resolved.push_back(resolve_inlay_hint(s,hint));
   }}
   const bool expected=state=="bound"||state=="rebound";
   if(match.size()!=static_cast<std::size_t>(expected)|| (expected && resolved.at(0).at("tooltip")!="Deduced type: int"))
       throw std::runtime_error("actual producer point hint mismatch");
   std::cout<<Json{{"state",state},{"nativeObservation",observed},{"normalizedPoint",point},{"matchingHints",match},{"resolutions",resolved}}.dump()<<'\n';
 }
}
