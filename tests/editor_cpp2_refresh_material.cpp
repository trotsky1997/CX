// SPDX-License-Identifier: Apache-2.0
#include "cpp2_compile_material.hpp"
#include <cassert>
#include <fstream>
using namespace cx;
static void put(const Path& p,const string& text){std::ofstream f(p);f<<text;}
int main(int argc,char** argv){
 assert(argc==2);const Path root=path(argv[1]);
 fs::create_directories(root);
 const auto original=root/"main.cpp2",generated=root/"main.cpp",map=root/"main.cpp.cxmap";
 put(original,"written");put(generated,"generated");put(map,"1 1\n");
 Json prior={{"language","cpp2"},{"source",u8(original)},{"generatedSource",u8(generated)},
   {"compilerSource",u8(generated)},{"sourceMap",u8(map)},{"sourceText","generated"}};
 append_cpp2_compile_materials(root,prior);
 const auto observed=analyzer_input_materials(root,{u8(generated)});
 auto query=[&](const Json& entry,const Json& text=Json("generated")){
   return refreshed_cpp2_compile_materials(root,entry,text,observed);
 };
 const auto expected=query(prior);
 assert(expected.size()==3&&expected[1]==prior["inputMaterials"][0]&&expected[2]==prior["inputMaterials"][1]);
 auto duplicate=prior;duplicate["inputMaterials"].push_back(prior["inputMaterials"][0]);assert(query(duplicate)==expected);
 auto conflict=duplicate; conflict["inputMaterials"].back()["text"]="different";assert(query(conflict)==observed);
 auto missing=prior;missing["inputMaterials"].erase(0);assert(query(missing)==observed);
 auto unrelated=prior;unrelated["language"]="cpp";assert(query(unrelated)==observed);
 assert(query(prior,"changed")==observed);
 put(generated,"changed");assert(query(prior)==observed);put(generated,"generated");
 put(original,"edited");assert(query(prior)==observed);put(original,"written");
 put(map,"2 1\n");assert(query(prior)==observed);put(map,"1 1\n");
 assert(query(prior)==expected);
}
