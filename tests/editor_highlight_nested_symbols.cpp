// SPDX-License-Identifier: Apache-2.0
#include "editor_document_highlights.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json position(int c){return {{"line",0},{"character",c}};}
Json range(int a,int b){return {{"start",position(a)},{"end",position(b)}};}
int main(){
    const string uri="file:///nested.cpp",text="f f f f x";
    Session s;s.snapshot=9;
    s.documents[uri]={{"text",text},{"version",7}};
    const auto ref=[&](int a,int version,const char* access){
        return Json{{"uri",uri},{"range",range(a,a+1)},{"version",version},{"access",access}};
    };
    const Json one={{"name","f"},{"identity",{{"provider","fixture"},{"id","scope-a"}}},
        {"range",range(0,1)},{"access","write"},{"references",Json::array({ref(2,7,"read"),ref(8,6,"read")})}};
    const Json two={{"name","f"},{"identity",{{"provider","fixture"},{"id","scope-b"}}},
        {"range",range(4,5)},{"references",Json::array({ref(6,7,"read")})}};
    const Json nested={{"name","container"},{"children",Json::array({one,{{"name","deeper"},{"children",Json::array({two})}}})}};
    s.provider_facts={{"snapshot",9},{"documents",{{uri,{{"version",7},{"sourceText",text},{"symbols",Json::array({nested})}}}}}};
    auto occurrences=current_symbol_occurrences(s);
    require(occurrences.size()==4,"nested explicit occurrences missing or stale reference retained");
    auto a=document_highlights(uri,text,7,position(0),occurrences);
    auto b=document_highlights(uri,text,7,position(4),occurrences);
    require(a==Json::array({{{"range",range(0,1)},{"kind",3}},{{"range",range(2,3)},{"kind",2}}}),"nested first symbol identity/ranges");
    require(b==Json::array({{{"range",range(4,5)},{"kind",1}},{{"range",range(6,7)},{"kind",2}}}),"deeper same-name identity conflated");
    require(document_highlights(uri,text,7,position(8),occurrences).empty(),"stale reference highlighted");
    auto& root=s.provider_facts["documents"][uri]["symbols"][0];
    auto& first=root["children"][0];
    auto& deeper=root["children"][1];
    root["uri"]=uri;root["version"]=7;
    first["uri"]="file://localhost/nested.cpp";first["version"]=7;
    require(current_symbol_occurrences(s).size()==4,"current explicit/alias binding lost");
    auto first_unavailable=[&](){
        auto current=current_symbol_occurrences(s);
        require(current.size()==2,"noncurrent declaration retained");
        require(document_highlights(uri,text,7,position(0),current).empty(),"noncurrent first declaration selected");
        require(document_highlights(uri,text,7,position(4),current)==b,"independent current sibling changed");
    };
    first["version"]=6;first_unavailable();first["version"]=7;
    first["version"]=7.0;first_unavailable();first["version"]=7;
    first["uri"]="file:///other.cpp";first_unavailable();first["uri"]=uri;
    deeper["version"]=6;
    auto current=current_symbol_occurrences(s);
    require(current.size()==2 && document_highlights(uri,text,7,position(4),current).empty(),"noncurrent parent child retained");
    deeper.erase("version");
    root["version"]=6;
    require(current_symbol_occurrences(s).empty(),"noncurrent root path retained");
    root["version"]=7;
    root["uri"]="file:///other.cpp";
    require(current_symbol_occurrences(s).empty(),"noncurrent root URI retained");
    root.erase("uri");root.erase("version");first.erase("uri");first.erase("version");
    require(current_symbol_occurrences(s).size()==4,"legacy optional row binding lost");
    s.documents[uri]["version"]=8;
    require(current_symbol_occurrences(s).empty(),"stale document provider occurrences accepted");
}
