// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include "editor_cxtsp.hpp"
#include <algorithm>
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
 const Json docs={{uri,{{"version",7},{"text",text},{"languageId","cpp"}}}};
 const auto unit=[&](int i,string bytes){return Json{{"status","collected"},{"source",u8(file)},{"sourceText",bytes},{"directory",u8(file.parent_path())},{"report",raws.at(i)}};};
 const auto a=unit(0,text),b=unit(1,text);
 const auto range=[&](std::size_t start,std::size_t end){return Json{{"start",offset_position(text,start)},{"end",offset_position(text,end)}};};
 const auto declaration=range(text.find("shared"),text.find("shared")+6);
 const auto use=range(text.rfind("shared"),text.rfind("shared")+6);
 const auto independent=range(text.find("independent"),text.find("independent")+11);
 auto request=[&](const Json& target){return Json{{"textDocument",{{"uri",uri},{"version",7}}},{"snapshot",9},{"range",target}};};
 for(const string state:{"first","second","duplicate","conflict","reordered","stale"}){
    Json units=Json::array({a});
    if(state=="second")units=Json::array({b});
    if(state=="duplicate")units=Json::array({a,a});
    if(state=="conflict")units=Json::array({a,b,a});
    if(state=="reordered")units=Json::array({b,a,b});
    if(state=="stale")units=Json::array({a,unit(1,"obsolete")});
    Session s;s.snapshot=9;s.documents=docs;
    s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,file.parent_path()));
    s.facts=s.provider_facts;
    const bool conflict=state=="conflict"||state=="reordered";
    const string spelling=state=="second"?"double":"int";
    for(bool native:{false,true}){
        s.native_tsp=native;
        auto query=[&](const Json& r){return native?cxtsp_snapshot_query(s,request(r)):native_snapshot_query(s,request(r));};
        const auto d=query(declaration),u=query(use),i=query(independent);
        if(conflict){
            require(d.at("status")=="typeAmbiguous"&&d.at("declaredType").is_null()&&d.at("ambiguousTypes")==Json::array({"declaredType"}),"ambiguous declaration");
            require(u.at("status")=="typeAmbiguous"&&u.at("declaredType").is_null()&&u.at("computedType").is_null()&&u.at("expectedType").is_null()&&u.at("ambiguousTypes")==Json::array({"declaredType","computedType","expectedType"}),"ambiguous expression roles");
        } else {
            require(d.at("status")=="ok"&&d.at("declaredType").at("spelling")==spelling,"native declared type");
            require(u.at("status")=="ok"&&u.at("computedType").at("spelling")==spelling,"native computed type");
        }
        require(i.at("status")=="ok"&&i.at("declaredType").at("spelling")=="long int","independent declaration");
        std::cout<<Json{{"state",state},{"nativeTsp",native},{"observations",s.provider_facts.at("documents").at(uri).at("types")},{"declared",d},{"computed",u},{"independent",i}}.dump()<<'\n';
    }
 }
}
