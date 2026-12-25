// SPDX-License-Identifier: Apache-2.0
#include "cpp2_compile_material.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;
static string bytes(const Path& file){std::ifstream in(file,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual original, generated and cppfront map required");
 const Path source=path(argv[1]),generated=path(argv[2]),map=path(argv[3]),root=source.parent_path();
 const Json input={{"source",u8(source)},{"generated",u8(generated)},{"sourceMap",u8(map)}};
 const Json unrelated={{"source",u8(root/"different.h2")},{"generated",u8(root/"different.hpp")},{"sourceMap",u8(root/"different.hpp.cxmap")}};
 Json entry={{"language","cpp2"},{"source",u8(source)},{"generatedSource",u8(generated)},{"compilerSource",u8(generated)},
    {"frontend",{{"sourceMapFormat","cx.cpp2.lines/1"},{"inputs",Json::array({unrelated,input})}}}};
 for(const string state:{"actual_nested","duplicate","wrong_generated","ambiguous","wrong_top_level","missing"}){
    auto row=entry;
    if(state=="duplicate")row["frontend"]["inputs"].push_back(input);
    if(state=="wrong_generated")row["compilerSource"]=u8(root/"wrong.cpp");
    if(state=="ambiguous"){auto bad=input;bad["sourceMap"]=u8(root/"other.cxmap");row["frontend"]["inputs"].push_back(bad);}
    if(state=="wrong_top_level")row["sourceMap"]=u8(root/"different.hpp.cxmap");
    if(state=="missing")row["frontend"]["inputs"]=Json::array({unrelated});
    append_cpp2_compile_materials(root,row);
    const bool current=state=="actual_nested"||state=="duplicate";
    const auto& materials=row.at("inputMaterials");
    require(materials.size()==(current?2u:1u),"unexpected input capture count");
    require(materials[0].at("text")==bytes(source)&&materials[0].at("role")=="original-Cpp2-input","original capture");
    if(current)require(row.at("sourceMap")==u8(map)&&materials[1].at("text")==bytes(map)&&materials[1].at("role")=="cpp2-source-line-map","actual nested generated map capture");
    std::cout<<Json{{"state",state},{"frontend",row.at("frontend")},{"materials",materials},{"map",row.value("sourceMap",string{})}}.dump()<<'\n';
 }
}
