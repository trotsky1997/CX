// SPDX-License-Identifier: Apache-2.0
#include "cpp2_compile_material.hpp"
#include <cassert>
using namespace cx;
int main(){
 const Path root="/tmp/cpp2-nested-material";
 const Json main={{"source","main.cpp2"},{"generated","build/main.cpp"},{"sourceMap","build/main.cpp.cxmap"}};
 const Json header={{"source","item.h2"},{"generated","build/item.hpp"},{"sourceMap","build/item.hpp.cxmap"}};
 Json entry={{"language","cpp2"},{"source","main.cpp2"},{"generatedSource","build/main.cpp"},
    {"compilerSource","build/main.cpp"},{"frontend",{{"sourceMapFormat","cx.cpp2.lines/1"},{"inputs",Json::array({header,main,main})}}}};
 assert(cpp2_compile_material_map(root,entry)==u8(root/"build/main.cpp.cxmap"));
 auto mismatch=entry;mismatch["compilerSource"]="build/other.cpp";
 assert(!cpp2_compile_material_map(root,mismatch));
 auto conflict=entry;auto other=main;other["sourceMap"]="build/other.cxmap";conflict["frontend"]["inputs"].push_back(other);
 assert(!cpp2_compile_material_map(root,conflict));
 auto missing=entry;missing["frontend"]["inputs"]=Json::array({header});
 assert(!cpp2_compile_material_map(root,missing));
 auto direct=entry;direct["sourceMap"]="build/item.hpp.cxmap";
 assert(!cpp2_compile_material_map(root,direct));
 auto wrapper=entry;wrapper["source"]="item.h2";wrapper["generatedSource"]="build/header-wrapper.cpp";wrapper["compilerSource"]="build/header-wrapper.cpp";
 assert(!cpp2_compile_material_map(root,wrapper));
}
