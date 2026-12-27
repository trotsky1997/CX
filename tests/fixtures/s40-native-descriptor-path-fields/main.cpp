// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
using Json=nlohmann::json;
// The actual three comparison operands, not the whole validator; its
// existing outer JSON exception rejection applies to these operations.
static bool path_fields_match(const Json& r,const cx::fs::path& source,
                              const cx::fs::path& object,const std::string& header){
    try {
        if(!cx::native_runtime_descriptor_text_is(r.at("source"),source.generic_string())||
           !cx::native_runtime_descriptor_text_is(r.at("object"),object.generic_string())||
           !cx::native_runtime_descriptor_text_is(r.at("roleHeader"),header))return false;
        return true;
    }catch(const Json::exception&){return false;}
}
int main(){
    const cx::fs::path source("/project/src/main.cpp"),object("/out/main.o");
    const char role_bytes[]={'r','o','l','e',char(),static_cast<char>(0x80),'h'};
    const std::string header(role_bytes,sizeof(role_bytes));
    const std::string shortened(role_bytes,4);
    const char high_bytes[]={'r','o','l','e',char(),static_cast<char>(0x81),'h'};
    const std::string high(high_bytes,sizeof(high_bytes));
    const auto* header_owner=header.data();
    Json r=Json::object();
    r["source"]=Json(source.generic_string());
    r["object"]=Json(object.generic_string());
    r["roleHeader"]=Json(header);
    if(!path_fields_match(r,source,object,header))return 1;
    unsigned refusals=0;
    if(path_fields_match(r,object,object,header))return 2;
    ++refusals;
    if(path_fields_match(r,source,source,header))return 3;
    ++refusals;
    if(path_fields_match(r,source,object,shortened)||
       path_fields_match(r,source,object,high))return 4;
    refusals+=2;
    const Json bad[]={Json(nullptr),Json(true),Json(17),Json::object(),Json::array()};
    const char* names[]={"source","object","roleHeader"};
    const Json original[]={Json(source.generic_string()),Json(object.generic_string()),Json(header)};
    for(unsigned field=0;field<3;++field){
        for(unsigned i=0;i<5;++i){
            r[names[field]]=bad[i];
            if(path_fields_match(r,source,object,header))return 5;
            ++refusals;
        }
        r[names[field]]=original[field];
    }
    for(unsigned missing=0;missing<3;++missing){
        Json partial=Json::object();
        for(unsigned i=0;i<3;++i)if(i!=missing)partial[names[i]]=original[i];
        if(path_fields_match(partial,source,object,header))return 6;
        ++refusals;
    }
    if(refusals!=22||!path_fields_match(r,source,object,header)||
       header.data()!=header_owner||header.size()!=sizeof(role_bytes))return 7;
    const auto& stored=r.at("roleHeader").get_ref<const std::string&>();
    if(stored.size()!=sizeof(role_bytes))return 8;
    for(unsigned i=0;i<sizeof(role_bytes);++i)
        if(stored[i]!=role_bytes[i]||header[i]!=role_bytes[i])return 9;
    return 42;
}
