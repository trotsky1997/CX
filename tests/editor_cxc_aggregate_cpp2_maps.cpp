// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path root="/tmp/aggregate-map-unit",source=root/"main.cpp2",generated=root/"main.cpp",map=root/"main.cpp.cxmap";
 const auto uri=document_file_uri(source),physical=document_file_uri(generated);
 const string original="item: int = 1;\n",cpp="int item=1;\n";
 const Json binding={{uri,{{"text",original},{"version",3}}},{physical,{{"text",cpp},{"version",4}}}};
 const Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(generated)},
    {"types",Json::array({{{"id",1},{"spelling","int"}}})},{"entities",Json::array({{{"id",2},{"name","item"},{"isVariable",true},{"isFunction",false}}})},
    {"observations",Json::array({{{"kind","declaration"},{"extent","byte-range"},{"entity",2},{"declared",1},
        {"file",u8(generated)},{"line",1},{"column",5},{"range",{{"file",u8(generated)},{"beginByte",4},{"endByte",8}}}}})}};
 Json entry={{"status","collected"},{"source",u8(source)},{"compilerSource",u8(generated)},{"directory",u8(root)},
    {"language","cpp2"},{"sourceText",cpp},{"report",report},{"sourceMap",u8(map)},
    {"inputMaterials",Json::array({{{"role","original-Cpp2-input"},{"path",u8(source)},{"state","file"},{"text",original}},
                                 {{"role","cpp2-source-line-map"},{"path",u8(map)},{"state","file"},{"text","1 1\n"}}})}};
 auto run=[&](Json entries){return cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",entries}},binding,9,root);};
 const auto yes=run(Json::array({entry,entry}));
 assert(yes.at("sourceMaps").size()==1 && yes.at("sourceMaps").at(0).at("originalUri")==uri);
 assert(yes.at("sourceMaps").at(0).at("generatedUri")==physical && yes.at("documents").contains(uri));
 auto stale=entry;stale["inputMaterials"][0]["text"]="stale";
 assert(!run(Json::array({stale})).contains("sourceMaps"));
 auto missing=entry;missing["inputMaterials"].erase(1);
 assert(!run(Json::array({missing})).contains("sourceMaps"));
 auto invalid=entry;invalid["inputMaterials"][1]["text"]="1 1 junk";
 assert(!run(Json::array({invalid})).contains("sourceMaps"));
 invalid=entry;invalid["inputMaterials"].push_back(invalid["inputMaterials"][1]);invalid["inputMaterials"][2]["text"]="2 1";
 assert(!run(Json::array({invalid})).contains("sourceMaps"));
 invalid=entry;invalid["inputMaterials"][1]["text"]="1 100";
 assert(!run(Json::array({invalid})).contains("sourceMaps"));
}
