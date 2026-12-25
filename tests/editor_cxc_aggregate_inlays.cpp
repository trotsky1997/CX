// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
static const Path file="/tmp/aggregate-inlay-unit.cpp";
static const string text="auto first=1; auto second=2;\n";
static Json raw(const char* name,const char* type) {
 return {{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},{"unit",u8(file)},{"types",Json::array()},{"observations",Json::array()},
  {"inlayObservations",Json::array({{{"file",u8(file)},{"line",1},{"column",text.find(name)+1},{"kind","auto"},{"name",name},{"type",type}}})}};
}
static Json unit(Json report,string source=text) {
 return {{"status","collected"},{"source",u8(file)},{"directory",u8(file.parent_path())},{"sourceText",source},{"report",report}};
}
int main(){
 const auto uri=document_file_uri(file);
 const Json bindings={{uri,{{"text",text},{"version",3}}}};
 const auto a=unit(raw("first","int")),b=unit(raw("second","double")),conflict=unit(raw("first","float"));
 const auto run=[&](Json units){return cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},bindings,8)["documents"];};
 const auto merged=run(Json::array({a,b,b}));
 assert(merged.at(uri).at("autoTypes").size()==2);
 assert(merged.at(uri).at("autoTypes").at(1).at("type")=="double");
 const auto disputed=run(Json::array({a,b,conflict,a}));
 assert(disputed.at(uri).at("autoTypes").size()==1 && disputed.at(uri).at("autoTypes").at(0).at("type")=="double");
 const auto stale=run(Json::array({a,unit(raw("first","float"),"old content")}));
 assert(stale.at(uri).at("autoTypes").size()==1 && stale.at(uri).at("autoTypes").at(0).at("type")=="int");
}
