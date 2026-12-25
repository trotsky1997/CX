// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path root="/tmp/observed-binding-unit",source=root/"primary.cpp",header=root/"header.hpp",sibling=root/"sibling.hpp";
 const auto uri=document_file_uri(source),target=document_file_uri(header),independent=document_file_uri(sibling);
 const string primary="int primary=7;\n",text="int observed=2;\n",old="int observed=1;\n",other="int independent=3;\n";
 const Json docs={{uri,{{"text",primary},{"version",3}}},{target,{{"text",text},{"version",4}}},{independent,{{"text",other},{"version",5}}}};
 auto obs=[](const Path& file,int entity,int length){return Json{{"kind","declaration"},{"extent","byte-range"},{"entity",entity},
    {"declared",1},{"file",u8(file)},{"line",1},{"column",5},{"range",{{"file",u8(file)},{"beginByte",4},{"endByte",4+length}}}};};
 const Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(source)},
    {"types",Json::array({{{"id",1},{"spelling","int"}}})},
    {"entities",Json::array({{{"id",1},{"name","primary"},{"isVariable",true},{"isFunction",false}},
        {{"id",2},{"name","observed"},{"isVariable",true},{"isFunction",false}},
        {{"id",3},{"name","independent"},{"isVariable",true},{"isFunction",false}}})},
    {"observations",Json::array({obs(source,1,7),obs(header,2,8),obs(sibling,3,11)})}};
 auto input=[](const Path& file,const string& bytes){return Json{{"path",u8(file)},{"state","file"},{"text",bytes}};};
 auto unit=[&](Json materials){materials.push_back(input(sibling,other));
    return Json{{"status","collected"},{"source",u8(source)},{"sourceText",primary},{"directory",u8(root)},{"inputMaterials",materials},{"report",report}};};
 auto check=[&](Json units,bool present,bool conflict){
    const auto facts=cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,root);
    assert(facts.at("documents").contains(uri)&&facts.at("documents").contains(independent)&&facts.at("documents").contains(target)==present);
    bool seen=false;for(const auto& item:facts.at("limitations"))if(item.at("code")=="compile_observed_binding_conflict"){
       seen=true;assert(item.at("uri")==target);
    }
    assert(seen==conflict);
 };
 const auto good=unit(Json::array({input(header,text),input(header,text)}));
 const auto bad=unit(Json::array({input(header,text),input(header,old),input(header,text)}));
 check(Json::array({good}),true,false);
 check(Json::array({bad}),false,true);
 check(Json::array({unit(Json::array({input(header,old),input(root/"sub"/".."/"header.hpp",text)}))}),false,true);
 check(Json::array({unit(Json::array({input(header,old)}))}),false,false);
 check(Json::array({unit(Json::array())}),false,false);
 check(Json::array({bad,good}),true,true);
}
