// SPDX-License-Identifier: Apache-2.0
#include "analyzer_project.hpp"
#include "editor_cxc_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* message){if(!yes)throw std::runtime_error(message);}
static string bytes(const Path& file){std::ifstream in(file,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
int main(int argc,char** argv){
 require(argc==6,"current source/header, old text, actual old/new reports required");
 const Path source=path(argv[1]),header=path(argv[2]),root=source.parent_path(),old_file=path(argv[3]);
 const auto uri=document_file_uri(source),independent=document_file_uri(header);
 const auto text=bytes(source),old=bytes(old_file),header_text=bytes(header);
 Json old_report,new_report;std::ifstream old_in(argv[4]),new_in(argv[5]);old_in>>old_report;new_in>>new_report;
 const Json docs={{uri,{{"text",text},{"version",7}}},{independent,{{"text",header_text},{"version",8}}}};
 const auto observed=analyzer_observed_inputs(root,new_report,root);
 Json current_primary,header_material;
 for(const auto& input:observed){
    if(input.at("path")==u8(source))current_primary=input;
    if(input.at("path")==u8(header))header_material=input;
 }
 require(current_primary.at("text")==text&&header_material.at("text")==header_text,"actual producer current physical input capture");
 auto old_primary=current_primary;old_primary["text"]=old;
 auto entry=[&](const Json& report,const string& primary,Json materials){return Json{{"status","collected"},
     {"source",u8(source)},{"compilerSource",u8(source)},{"directory",u8(root)},{"sourceText",primary},{"inputMaterials",materials},{"report",report}};};
 const auto good=entry(new_report,text,Json::array({current_primary,header_material}));
 const auto bad=entry(old_report,old,Json::array({current_primary,header_material}));
 const auto reverse_bad=entry(new_report,text,Json::array({current_primary,old_primary,header_material}));
 for(const string state:{"current","stale_consistent","stale_primary_conflict","current_primary_conflict","no_primary_material","independent_good_unit"}){
    Json units=Json::array({good});
    if(state=="stale_consistent")units=Json::array({entry(old_report,old,Json::array({old_primary,header_material}))});
    if(state=="stale_primary_conflict")units=Json::array({bad});
    if(state=="current_primary_conflict")units=Json::array({reverse_bad});
    if(state=="no_primary_material")units=Json::array({entry(new_report,text,Json::array({header_material}))});
    if(state=="independent_good_unit")units=Json::array({bad,good});
    const auto result=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,root);
    const auto documents=normalize_facts(result).at("documents");
    const bool primary=state=="current"||state=="no_primary_material"||state=="independent_good_unit";
    require(documents.contains(uri)==primary,"primary bound despite stale/contradictory material");
    require(documents.contains(independent),"independent current header facts lost");
    const auto declaration=[&](const string& doc,const string& name,const string& spelling){
        bool seen=false;
        for(const auto& row:documents.at(doc).at("types")) {
            if(!row.contains("cx")||!row.at("cx").contains("entity")||row.at("cx").at("entity").value("name",string{})!=name||
                row.at("cx").value("observationKind",string{})!="declaration")continue;
            require(row.at("declared").at("spelling")==spelling,"incorrect actual declared type");
            seen=true;
        }
        return seen;
    };
    require(declaration(independent,"independent","int"),"actual independent declaration absent");
    if(primary)require(declaration(uri,"primary","double"),"actual new primary declaration absent");
    bool conflict=false;
    for(const auto& lim:result.at("limitations"))if(lim.at("code")=="compile_primary_binding_conflict"){
        require(lim.at("uri")==uri,"conflict uri mismatch");conflict=true;
    }
    require(conflict==(state=="stale_primary_conflict"||state=="current_primary_conflict"||state=="independent_good_unit"),"conflict coverage");
    std::cout<<Json{{"state",state},{"inputMaterials",units[0].at("inputMaterials")},{"documents",documents},{"limitations",result.at("limitations")}}.dump()<<'\n';
 }
}
