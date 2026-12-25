// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path root="/tmp/primary-material-unit",source=root/"primary.cpp",header=root/"header.hpp";
 const auto uri=document_file_uri(source),independent=document_file_uri(header);
 const string text="int primary=1;\n",old="int primary=2;\n",include="int other=3;\n";
 const Json docs={{uri,{{"text",text},{"version",3}}},{independent,{{"text",include},{"version",4}}}};
 auto observation=[](const Path& file,const char* name,int entity,int length){return Json{
     {"kind","declaration"},{"extent","byte-range"},{"entity",entity},{"declared",1},
     {"file",u8(file)},{"line",1},{"column",5},{"range",{{"file",u8(file)},{"beginByte",4},{"endByte",4+length}}}};};
 const Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(source)},
     {"types",Json::array({{{"id",1},{"spelling","int"}}})},
     {"entities",Json::array({{{"id",1},{"name","primary"},{"isVariable",true},{"isFunction",false}},
         {{"id",2},{"name","other"},{"isVariable",true},{"isFunction",false}}})},
     {"observations",Json::array({observation(source,"primary",1,7),observation(header,"other",2,5)})}};
 auto input=[](const Path& file,const string& bytes){return Json{{"path",u8(file)},{"state","file"},{"text",bytes}};};
 auto entry=[&](string primary,Json materials){return Json{{"status","collected"},{"source",u8(source)},
     {"compilerSource",u8(source)},{"directory",u8(root)},{"sourceText",primary},{"inputMaterials",materials},{"report",report}};};
 auto run=[&](Json units){return cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,root);};
 const auto good=entry(text,Json::array({input(source,text),input(header,include)}));
 auto expect=[&](Json facts,bool bound,bool conflict){
    assert(facts.at("documents").contains(uri)==bound && facts.at("documents").contains(independent));
    bool seen=false;for(const auto& lim:facts.at("limitations"))if(lim.at("code")=="compile_primary_binding_conflict"){
        seen=true;assert(lim.at("uri")==uri);
    }
    assert(seen==conflict);
 };
 expect(run(Json::array({good})),true,false);
 expect(run(Json::array({entry(text,Json::array({input(header,include),input(source,text),input(source,old)}))})),false,true);
 expect(run(Json::array({entry(old,Json::array({input(header,include),input(source,text)}))})),false,true);
 expect(run(Json::array({entry(text,Json::array({input(header,include)}))})),true,false);
 expect(run(Json::array({entry(old,Json::array({input(header,include),input(source,old)}))})),false,false);
 expect(run(Json::array({entry(old,Json::array({input(header,include),input(source,text)})),good})),true,true);
}
