// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_semantic_range_tokens.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* message){if(!yes)throw std::runtime_error(message);}
int main(int argc,char** argv){
 require(argc==5,"source and three real native reports required");
 const Path file=path(argv[1]);const auto uri=document_file_uri(file);
 std::ifstream source(file);std::ostringstream buf;buf<<source.rdbuf();const string text=buf.str();
 Json raws=Json::array();
 for(int i=2;i<5;++i){Json j;std::ifstream in(argv[i]);in>>j;raws.push_back(j);}
 const auto range=[&](const char* name){const auto at=text.find(name);return Json{{"start",offset_position(text,at)},{"end",offset_position(text,at+string(name).size())}};};
 const auto row=[&](const char* name,int type){return Json{{"range",range(name)},{"type",type},{"modifiers",1}};};
 const auto A=row("first",5),B=row("second",5),S=row("shared",5),C=row("shared",4);
 const auto unit=[&](int i,string bytes){return Json{{"status","collected"},{"source",u8(file)},{"sourceText",bytes},{"directory",u8(file.parent_path())},{"report",raws.at(i)}};};
 const auto a=unit(0,text),b=unit(1,text),c=unit(2,text);
 const Json docs={{uri,{{"version",7},{"text",text}}}};
 for(std::size_t i=0;i<raws.size();++i){
    const auto actual=cxc_type_facts(raws[i],docs,9,file.parent_path()).at("documents").at(uri).at("semantic");
    const auto expect=i==0?Json::array({A,S}):i==1?Json::array({B,S}):Json::array({A,C});
    require(actual.size()==expect.size(),"native count");
    for(const auto& token:expect)require(std::find(actual.begin(),actual.end(),token)!=actual.end(),"actual native classification mismatch");
 }
 for(const string state:{"first","merged","reordered","conflict","stale"}){
    Json units=Json::array({a});
    if(state=="merged")units=Json::array({a,b,b});
    if(state=="reordered")units=Json::array({b,a,b});
    if(state=="conflict")units=Json::array({a,b,c,a});
    if(state=="stale")units=Json::array({a,unit(2,"obsolete")});
    Session s;s.snapshot=9;s.local_provider=true;s.documents=docs;
    s.local_documents[uri]=local_document_facts(uri,docs.at(uri));
    const auto local=s.local_documents.at(uri).at("semantic");
    s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,9,file.parent_path()));
    const auto& doc=s.provider_facts.at("documents").at(uri);
    require(doc.at("semanticCoverage")=="partial","partial coverage unchanged");
    const auto rows=doc.at("semantic");
    const bool merged=state=="merged"||state=="reordered"||state=="conflict";
    const auto expected=state=="conflict"?Json::array({A,B,S,C}):merged?Json::array({A,B,S}):Json::array({A,S});
    require(rows.size()==expected.size(),"aggregate exact rows");
    for(const auto& token:expected)require(std::find(rows.begin(),rows.end(),token)!=rows.end(),"missing producer row");
    const Json request={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",0}}},{"end",offset_position(text,text.size())}}}};
    const auto actual=semantic_tokens_range(s,request);
    auto lexical_snapshot=s.provider_facts;
    s.provider_facts=Json::object();
    const auto lexical=semantic_tokens_range(s,request);
    auto decode=[](const Json& segments){
        std::map<std::pair<std::size_t,std::size_t>,Json> result;
        std::size_t line=0,col=0;
        for(std::size_t i=0;i<segments.size();i+=5){
            const auto d=segments[i].get<std::size_t>();line+=d;
            col=d?segments[i+1].get<std::size_t>():col+segments[i+1].get<std::size_t>();
            result[{line,col}]=Json::array({segments[i+2],segments[i+3],segments[i+4]});
        }
        return result;
    };
    const auto decoded=decode(actual), fallback=decode(lexical);
    require(decoded.at({0,0})==fallback.at({0,0}),"local comment unchanged");
    auto check=[&](const char* name,bool native) {
        const auto pos=range(name).at("start");const auto key=std::pair{pos.at("line").get<std::size_t>(),pos.at("character").get<std::size_t>()};
        if(native)require(decoded.at(key)==Json::array({string(name).size(),5,1}),"native token not projected");
        else {
            auto it=fallback.find(key),actual_it=decoded.find(key);
            require((it==fallback.end()&&actual_it==decoded.end())||(it!=fallback.end()&&actual_it!=decoded.end()&&it->second==actual_it->second),"lexical fallback mismatch");
        }
    };
    check("first",true);check("second",merged);check("shared",state!="conflict");
    std::cout<<Json{{"state",state},{"normalized",rows},{"localTokens",local},{"encoded",actual},{"lexicalEncoded",lexical}}.dump()<<'\n';
 }
}
