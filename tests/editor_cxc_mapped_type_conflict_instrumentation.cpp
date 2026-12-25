// SPDX-License-Identifier: Apache-2.0
#include "cpp2_compile_material.hpp"
#include "editor_cxc_facts.hpp"
#include "editor_cxtsp.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* message){if(!yes)throw std::runtime_error(message);}
static string bytes(const Path& file){std::ifstream in(file,std::ios::binary);std::ostringstream buf;buf<<in.rdbuf();return buf.str();}
int main(int argc,char** argv){
 require(argc==6,"original, generated, map and two real native reports required");
 const Path source=path(argv[1]),generated=path(argv[2]),map=path(argv[3]),root=source.parent_path();
 const auto original=document_file_uri(source),physical=document_file_uri(generated);
 const auto original_text=bytes(source),generated_text=bytes(generated);
 Json reports=Json::array();for(int i=4;i<6;++i){Json report;std::ifstream input(argv[i]);input>>report;reports.push_back(report);}
 auto unit=[&](int index){
    Json row={{"status","collected"},{"language","cpp2"},{"source",u8(source)},{"generatedSource",u8(generated)},
        {"compilerSource",u8(generated)},{"directory",u8(root)},{"sourceText",generated_text},{"report",reports[index]},
        {"frontend",{{"sourceMapFormat","cx.cpp2.lines/1"},{"inputs",Json::array({{{"source",u8(source)},{"generated",u8(generated)},{"sourceMap",u8(map)}}})}}}};
    append_cpp2_compile_materials(root,row);
    require(row.at("inputMaterials").size()==2,"actual recorded original and map missing");
    return row;
 };
 const auto a=unit(0),b=unit(1);
 const Json docs={{original,{{"version",7},{"text",original_text},{"languageId","cpp2"}}},
                  {physical,{{"version",8},{"text",generated_text},{"languageId","cpp"}}}};
 auto span=[&](std::size_t at,std::size_t length){return Json{{"start",offset_position(original_text,at)},{"end",offset_position(original_text,at+length)}};};
 const auto declaration=span(original_text.find("total"),5),use=span(original_text.rfind("total"),5),independent=span(original_text.find("independent"),11);
 auto request=[&](const Json& r){return Json{{"textDocument",{{"uri",original},{"version",7}}},{"range",r},{"snapshot",9}};};
 for(const string state:{"first","second","duplicate","conflict","reordered","stale"}){
    Json entries=Json::array({a});
    if(state=="second")entries=Json::array({b});
    if(state=="duplicate")entries=Json::array({a,a});
    if(state=="conflict")entries=Json::array({a,b,a});
    if(state=="reordered")entries=Json::array({b,a,b});
    if(state=="stale"){auto old=b;old["sourceText"]="obsolete";entries.push_back(old);}
    Session s;s.native_tsp=true;s.snapshot=9;s.documents=docs;
    s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",entries}},docs,9,root));
    s.facts=s.provider_facts;
    const bool conflict=state=="conflict"||state=="reordered";
    const string spelling=state=="second"?"long int":"int";
    const auto d=cxtsp_snapshot_query(s,request(declaration)),u=cxtsp_snapshot_query(s,request(use)),i=cxtsp_snapshot_query(s,request(independent));
    require(i.at("status")=="ok"&&i.at("declaredType").at("spelling")=="int","independent mapped declaration");
    if(conflict){
        require(d.at("status")=="typeAmbiguous"&&d.at("declaredType").is_null()&&d.at("ambiguousTypes")==Json::array({"declaredType"}),"mapped declaration conflict");
        require(u.at("status")=="typeAmbiguous"&&u.at("declaredType").is_null()&&u.at("computedType").is_null()&&u.at("ambiguousTypes")==Json::array({"declaredType","computedType"}),"mapped use conflict roles");
    }else{
        require(d.at("status")=="ok"&&d.at("declaredType").at("spelling")==spelling,"mapped declaration selected");
        require(u.at("status")=="ok"&&u.at("computedType").at("spelling")==spelling,"mapped use selected");
    }
    require(u.at("expectedType").at("spelling")=="int"&&u.at("expectedType").at("sourceMapping").at("originalRange")==use,"independent expected role missing");
    bool direct_error=false;
    try {
       const auto direct=cxtsp_mapped_type(s,Json{{"snapshot",9},{"arg",{{"uri",original},{"range",use}}}},"computed");
       require(!conflict&&direct&&direct->at("spelling")==spelling,"direct mapped type result");
    } catch(const RpcFault& fault){direct_error=fault.code==-32802;}
    require(direct_error==conflict,"direct mapped type error contract");
    std::cout<<Json{{"state",state},{"maps",s.provider_facts.at("sourceMaps")},{"declared",d},{"computed",u},{"independent",i},{"directError",direct_error}}.dump()<<'\n';
 }
}
