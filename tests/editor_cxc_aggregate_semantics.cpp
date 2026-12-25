// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
static const Path file="/tmp/aggregate-semantics-unit.cpp";
static const string text="int first; int second;\n";
static const auto uri=document_file_uri(file);
static Json token(const char* name,int type) {
 const auto start=text.find(name);
 return {{"range",{{"start",offset_position(text,start)},{"end",offset_position(text,start+string(name).size())}}},{"type",type},{"modifiers",1}};
}
static Json material(Json rows, bool partial, string source=text, int version=3) {
 Json doc={{"version",version},{"sourceText",source},{"semantic",rows}};
 if(partial)doc["semanticCoverage"]="partial";
 return {{"status","collected"},{"source",u8(file)},{"directory",u8(file.parent_path())},{"sourceText",text},
 {"report",{{"format","cx-editor-facts/1"},{"provider","cxc"},{"documents",{{uri,doc}}}}}};
}
int main(){
 const Json bindings={{uri,{{"text",text},{"version",3}}}};
 const auto a=token("first",5), b=token("second",5), c=token("first",4);
 const auto A=material(Json::array({a}),true),B=material(Json::array({b}),true),C=material(Json::array({c}),true);
 const auto run=[&](Json units){return cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},bindings,8)["documents"].at(uri);};
 auto merged=run(Json::array({A,B,B,C,A}));
 assert(merged.at("semanticCoverage")=="partial" && merged.at("semantic")==Json::array({a,b,c}));
 auto complete=run(Json::array({material(Json::array({a}),false),B}));
 assert(!complete.contains("semanticCoverage")&&complete.at("semantic")==Json::array({a}));
 auto empty=run(Json::array({material(Json::array(),false),B}));
 assert(!empty.contains("semanticCoverage")&&empty.at("semantic").empty());
 auto stale=run(Json::array({A,material(Json::array({b}),true,text,2)}));
 assert(stale.at("semantic")==Json::array({a}));
 auto foreign=run(Json::array({A,material(Json::array({b}),true,"int first; int foreign;\n")}));
 assert(foreign.at("semantic")==Json::array({a}));
}
