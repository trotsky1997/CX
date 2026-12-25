// SPDX-License-Identifier: Apache-2.0
#include "editor_project_refresh.hpp"
#include "cpp2_compile_material.hpp"
#include "editor_cxc_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static string bytes(const Path& f){std::ifstream in(f,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==5,"real cppfront original/generated/map and CXC editor report required");
 const Path original=path(argv[1]),generated=path(argv[2]),map=path(argv[3]),root=original.parent_path();
 const auto orig=document_file_uri(original),gen=document_file_uri(generated),other=document_file_uri(root/"different.cpp2");
 const auto o=bytes(original),g=bytes(generated);Json report;std::ifstream in(argv[4]);in>>report;
 require(report.at("format")=="cxc.editor-facts.v1","native report required");
 Json prior={{"language","cpp2"},{"source",u8(original)},{"generatedSource",u8(generated)},{"compilerSource",u8(generated)},{"sourceMap",u8(map)},{"sourceText",g},{"status","collected"},{"directory",u8(root)},{"report",report}};
 append_cpp2_compile_materials(root,prior);
 prior["inputMaterials"]=refreshed_cpp2_compile_materials(root,prior,g,analyzer_observed_inputs(root,report,root));
 Session session;session.root=root;
 const Json docs={{orig,{{"text",o},{"version",7},{"languageId","cpp2"}}},{gen,{{"text",g},{"version",8},{"languageId","cpp"}}},{other,{{"text","unrelated unsaved"},{"version",9},{"languageId","cpp2"}}}};
 for(const string state:{"current","unrelated_original","unsaved_original","closed_original","closed_generated","no_mapping"}){
   session.documents=docs;
   if(state=="unsaved_original")session.documents[orig]["text"]=o+"\n";
   if(state=="closed_original")session.documents.erase(orig);
   if(state=="closed_generated")session.documents.erase(gen);
   const auto selected=state=="unrelated_original"?other:state=="no_mapping"?string{}:orig;
   const auto bound=project_fact_bindings(session,gen,selected);
   const auto facts=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",Json::array({prior})}},bound,17,root);
   const bool current=state=="current";
   require(bound.contains(orig)==current&&!bound.contains(other),"mapping-only source binding");
   require(facts.at("documents").contains(gen)==(state!="closed_generated"),"physical generated evidence");
   const auto maps=facts.value("sourceMaps",Json::array());
   require(current?!maps.empty():maps.empty(),"mapped projection availability");
   if(current)require(facts.at("documents").at(orig).value("language",string{})=="cpp2","original not physical C++");
   std::cout<<Json{{"state",state},{"bindings",bound},{"documents",facts.at("documents")},{"maps",maps}}.dump()<<'\n';
 }
}
