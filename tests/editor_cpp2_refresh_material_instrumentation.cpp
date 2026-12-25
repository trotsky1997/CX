// SPDX-License-Identifier: Apache-2.0
#include "cpp2_compile_material.hpp"
#include "editor_cxc_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static string bytes(const Path& file){std::ifstream in(file,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
static void put(const Path& file,const string& value){std::ofstream out(file,std::ios::binary);out<<value;}
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==5,"actual source/generated/map/native report required");
 const Path source=path(argv[1]),generated=path(argv[2]),map=path(argv[3]),root=source.parent_path();
 const auto original_text=bytes(source),generated_text=bytes(generated),map_text=bytes(map);
 Json report;std::ifstream input(argv[4]);input>>report;
 require(report.at("format")=="cxc.editor-facts.v1","native editor report");
 Json prior={{"language","cpp2"},{"source",u8(source)},{"generatedSource",u8(generated)},{"compilerSource",u8(generated)},
   {"sourceText",generated_text},{"status","collected"},{"directory",u8(root)},{"report",report},
   {"frontend",{{"sourceMapFormat","cx.cpp2.lines/1"},{"inputs",Json::array({{{"source",u8(source)},{"generated",u8(generated)},{"sourceMap",u8(map)}}})}}}};
 append_cpp2_compile_materials(root,prior);
 const auto original_uri=document_file_uri(source),generated_uri=document_file_uri(generated);
 const Json docs={{original_uri,{{"version",1},{"text",original_text}}},{generated_uri,{{"version",2},{"text",generated_text}}}};
 const auto observed=analyzer_observed_inputs(root,report,root);
 require(!observed.empty(),"actual observed native generated input");
 for(const string state:{"current","duplicate","missing","map_changed","original_changed","generated_changed","new_generated_bytes"}){
    auto row=prior;
    if(state=="duplicate")row["inputMaterials"].push_back(row["inputMaterials"][1]);
    if(state=="missing")row["inputMaterials"].erase(1);
    if(state=="map_changed")put(map,map_text+"1 1\n");
    if(state=="original_changed")put(source,original_text+"\n");
    if(state=="generated_changed")put(generated,generated_text+"\n");
    const auto semantic_bytes=state=="new_generated_bytes"?generated_text+"\n":generated_text;
    row["inputMaterials"]=refreshed_cpp2_compile_materials(root,row,semantic_bytes,observed);
    put(map,map_text);put(source,original_text);put(generated,generated_text);
    const auto result=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",Json::array({row})}},docs,7,root);
    const bool current=state=="current"||state=="duplicate";
    require(row["inputMaterials"].size()==observed.size()+(current?2:0),"historical retention count");
    const auto maps=result.value("sourceMaps",Json::array());
    require(current?!maps.empty():maps.empty(),"unexpected historical mapping");
    require(result.at("documents").contains(generated_uri),"generated native facts lost");
    std::cout<<Json{{"state",state},{"materials",row["inputMaterials"]},{"sourceMaps",maps},{"generatedFacts",result.at("documents").at(generated_uri)}}.dump()<<'\n';
 }
}
