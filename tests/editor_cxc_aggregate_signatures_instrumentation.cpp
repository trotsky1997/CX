// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_signature_from_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* message){if(!yes)throw std::runtime_error(message);}
int main(int argc,char** argv){
 require(argc==4,"source and two real native reports required");
 const Path file=path(argv[1]);const auto uri=document_file_uri(file);
 std::ifstream source(file);std::ostringstream buf;buf<<source.rdbuf();const string text=buf.str();
 Json raws=Json::array();
 for(int i=2;i<4;++i){Json j;std::ifstream in(argv[i]);in>>j;raws.push_back(j);}
 const auto at=text.rfind("transform"),other=text.rfind("independent");
 const Json docs={{uri,{{"version",7},{"text",text}}}};
 const auto model=local_document_facts(uri,docs.at(uri));
 const auto cursor=text.find("ARG)",at),other_cursor=text.find("7L)",other);
 const Json caps={{"textDocument",{{"signatureHelp",{{"signatureInformation",{
    {"parameterInformation",{{"labelOffsetSupport",true}}},{"activeParameterSupport",true}}}}}}}};
 const auto lexical=signature_help_for_model(model,nullptr,text,cursor,caps);
 require(lexical.is_object()&&!lexical.at("signatures").empty(),"ordinary lexical signature missing");
 std::cout<<Json{{"state","unavailable"},{"response",lexical}}.dump()<<'\n';
 const auto unit=[&](int i,string bytes){return Json{{"status","collected"},{"source",u8(file)},{"sourceText",bytes},{"directory",u8(file.parent_path())},{"report",raws.at(i)}};};
 const auto a=unit(0,text),b=unit(1,text);
 auto labels=[](const Json& response){Json selected=Json::array();if(response.is_object())for(const auto& row:response.at("signatures"))if(row.at("documentation")=="CXC selected direct call")selected.push_back(row.at("label"));return selected;};
 Json expected=Json::array();
 for(std::size_t i=0;i<raws.size();++i){
    const auto doc=normalize_facts(cxc_type_facts(raws[i],docs,9,file.parent_path())).at("documents").at(uri);
    const auto actual=labels(signature_from_facts(doc,text,at,"transform",0));
    require(actual.size()==1,"native selected direct call missing");
    const auto spelling=actual.at(0).get<string>();
    require(spelling==(i==0?"int transform(int item)":"double transform(double item)"),"actual native selected type mismatch");
    expected.push_back(actual.at(0));
    const auto unrelated=labels(signature_from_facts(doc,text,other,"independent",0));
    require(unrelated.size()==1 && unrelated.at(0)=="long int independent(long int item)","independent actual selected call mismatch");
 }
 for(const string state:{"first","second","duplicate","conflict","reordered","stale"}){
    Json units=Json::array({a});
    if(state=="second")units=Json::array({b});
    if(state=="duplicate")units=Json::array({a,a});
    if(state=="conflict")units=Json::array({a,b,a});
    if(state=="reordered")units=Json::array({b,a,b});
    if(state=="stale")units=Json::array({a,unit(1,"obsolete")});
    const auto doc=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,file.parent_path())).at("documents").at(uri);
    const auto selected=signature_help_for_model(model,&doc,text,cursor,caps);
    const auto independent=signature_help_for_model(model,&doc,text,other_cursor,caps);
    const bool conflict=state=="conflict"||state=="reordered";
    if(conflict)require(selected.is_null(),"ambiguous selected native direct call survived");
    else require(labels(selected)==Json::array({expected.at(state=="second"?1:0)}),"selected native signature changed");
    require(labels(independent)==Json::array({"long int independent(long int item)"}),"independent signature lost");
    Json observed=Json::array();
    for(const auto& row:doc.at("types")) if(row.contains("cx")&&row.at("cx").contains("callContext"))observed.push_back(row);
    std::cout<<Json{{"state",state},{"normalizedCallRows",observed},{"selected",selected},{"independent",independent}}.dump()<<'\n';
 }
}
