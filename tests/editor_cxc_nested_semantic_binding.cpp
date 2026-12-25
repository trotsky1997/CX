// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path root="/tmp/nested-semantic-unit",source=root/"primary.cpp",header=root/"header.hpp";
 const auto uri=document_file_uri(source),independent=document_file_uri(header);
 const string text="int primary=1;\n",old="int primary=2;\n",include="int other=3;\n";
 const Json docs={{uri,{{"text",text},{"version",3}}},{independent,{{"text",include},{"version",4}}}};
 auto observation=[](const Path& file,int entity,int length){return Json{{"kind","declaration"},{"extent","byte-range"},
     {"entity",entity},{"declared",1},{"file",u8(file)},{"line",1},{"column",5},
     {"range",{{"file",u8(file)},{"beginByte",4},{"endByte",4+length}}}};};
 const Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(source)},
     {"types",Json::array({{{"id",1},{"spelling","int"}}})},
     {"entities",Json::array({{{"id",1},{"name","primary"},{"isVariable",true},{"isFunction",false}},
         {{"id",2},{"name","other"},{"isVariable",true},{"isFunction",false}}})},
     {"observations",Json::array({observation(source,1,7),observation(header,2,5)})}};
 const Json lowir={{"schema","cxc.gpu-stage.v1"},{"factsSchema","cxc.lowir-facts.v1"},{"functions",Json::array()}};
 Json unit={{"status","collected"},{"source",u8(source)},{"compilerSource",u8(source)},{"directory",u8(root)},
     {"sourceText",text},{"report",lowir},{"inputMaterials",Json::array({{{"path",u8(source)},{"state","file"},{"text",text}},
        {{"path",u8(header)},{"state","file"},{"text",include}}})},
     {"semantic",{{"status","collected"},{"sourceText",text},{"report",report}}}};
 auto run=[&](Json row){return cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",Json::array({row})}},docs,9,root);};
 auto check=[&](Json row,bool primary,string conflict,bool lowir_present){
    const auto actual=run(row);assert(actual.at("documents").contains(uri)==primary&&actual.at("documents").contains(independent));
    bool matching=false,advisory=false;
    for(const auto& item:actual.at("limitations")){
        if(item.at("code")==conflict){matching=true;assert(item.at("uri")==uri);}
        if(item.at("code")=="lowir_advisory")advisory=true;
    }
    assert(matching==!conflict.empty()&&advisory==lowir_present);
 };
 check(unit,true,"",true);
 auto stale=unit;stale["semantic"]["sourceText"]=old;
 check(stale,false,"compile_semantic_binding_conflict",true);
 auto missing=unit;missing["semantic"].erase("sourceText");
 check(missing,false,"compile_semantic_binding_unavailable",true);
 auto invalid=unit;invalid["semantic"]["sourceText"]=42;
 check(invalid,false,"compile_semantic_binding_unavailable",true);
 stale["report"]=report;check(stale,false,"compile_semantic_binding_conflict",false);
 auto direct=unit;direct["report"]=report;direct.erase("semantic");check(direct,true,"",false);
}
