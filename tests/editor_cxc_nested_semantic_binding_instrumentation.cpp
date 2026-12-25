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
 require(argc==7,"current source/header, old text, native old and current editor reports, actual current LowIR required");
 const Path source=path(argv[1]),header=path(argv[2]),root=source.parent_path();
 const auto uri=document_file_uri(source),independent=document_file_uri(header);
 const auto text=bytes(source),old=bytes(path(argv[3])),header_text=bytes(header);
 Json prior,current,lowir;std::ifstream a(argv[4]),b(argv[5]),c(argv[6]);a>>prior;b>>current;c>>lowir;
 require(lowir.at("factsSchema")=="cxc.lowir-facts.v1"&&!lowir.at("functions").empty(),"actual current LowIR function report missing");
 const Json docs={{uri,{{"text",text},{"version",7}}},{independent,{{"text",header_text},{"version",8}}}};
 const auto materials=analyzer_observed_inputs(root,current,root);
 Json base={{"status","collected"},{"source",u8(source)},{"compilerSource",u8(source)},{"directory",u8(root)},
    {"sourceText",text},{"inputMaterials",materials},{"report",lowir},
    {"semantic",{{"status","collected"},{"report",current},{"sourceText",text}}}};
 for(const string state:{"current","stale_nested","missing_nested","invalid_nested","stale_native_alias","direct"}){
    auto row=base;
    if(state=="stale_nested"||state=="stale_native_alias"){
        row["semantic"]["report"]=prior;row["semantic"]["sourceText"]=old;
    }
    if(state=="missing_nested")row["semantic"].erase("sourceText");
    if(state=="invalid_nested")row["semantic"]["sourceText"]=42;
    if(state=="stale_native_alias")row["report"]=prior;
    if(state=="direct"){row["report"]=current;row.erase("semantic");}
    const auto raw=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",Json::array({row})}},docs,9,root);
    const auto normalized=normalize_facts(raw);
    const auto& documents=normalized.at("documents");
    const bool bound=state=="current"||state=="direct";
    require(documents.contains(uri)==bound,"stale/unbound nested semantic primary survived");
    require(documents.contains(independent),"independent actual header missing");
    auto check=[&](const string& doc,const string& name,const string& spelling){
        bool seen=false;
        for(const auto& entry:documents.at(doc).at("types")){
            if(!entry.contains("cx")||!entry.at("cx").contains("entity")||
                entry.at("cx").at("entity").value("name",string{})!=name||
                entry.at("cx").value("observationKind",string{})!="declaration")continue;
            require(entry.at("declared").at("spelling")==spelling,"actual type mismatch");
            seen=true;
        }
        require(seen,"missing declaration");
    };
    check(independent,"independent","int");if(bound)check(uri,"primary","double");
    bool conflict=false,unavailable=false,advisory=false;
    for(const auto& lim:raw.at("limitations")){
        const auto code=lim.at("code");
        if(code=="compile_semantic_binding_conflict"){conflict=true;require(lim.at("uri")==uri,"semantic conflict URI");}
        if(code=="compile_semantic_binding_unavailable"){unavailable=true;require(lim.at("uri")==uri,"unavailable URI");}
        if(code=="lowir_advisory")advisory=true;
    }
    require(conflict==(state=="stale_nested"||state=="stale_native_alias"),"semantic conflict limitation");
    require(unavailable==(state=="missing_nested"||state=="invalid_nested"),"nested unavailable limitation");
    require(advisory==(state!="direct"&&state!="stale_native_alias"),"actual independent LowIR ingestion");
    std::cout<<Json{{"state",state},{"documents",documents},{"limitations",raw.at("limitations")},
        {"actualLowirFunctionCount",lowir.at("functions").size()}}.dump()<<'\n';
 }
}
