// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
using Json=nlohmann::json;
// Exact changed scalar field test and live name retrieval in the real
// cx.core export-record loop; not an export-record or SDK validator.
static bool checked(const Json& record){
    try{
        const auto name=record.at("name").get<std::string>();
        return cx::native_runtime_descriptor_text_is(record.at("symbol"),name);
    }catch(const Json::exception&){return false;}
}
int main(){
    const std::string names[]={"cx_core_byte_in_range","cx_core_capacity_in_range"};
    const std::string other_module[]={"cx_sdk_min","cx_sdk_max"};
    const char* owners[]={names[0].data(),names[1].data()};
    Json records[2]={Json::object(),Json::object()};
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    unsigned accepted=0,rejected=0;
    for(unsigned i=0;i<2;++i){
        records[i]["name"]=names[i];records[i]["symbol"]=names[i];
        const auto& record=records[i];
        const char* stored_name=record.at("name").get_ref<const std::string&>().data();
        const char* stored_symbol=record.at("symbol").get_ref<const std::string&>().data();
        const auto actual_name=record.at("name").get<std::string>();
        const auto* copied=actual_name.data();
        if(actual_name!=names[i]||copied==stored_name||
           !cx::native_runtime_descriptor_text_is(record.at("symbol"),actual_name)||
           !checked(record))return 1;
        ++accepted;
        Json altered=record;altered["symbol"]=names[1-i];
        if(checked(altered))return 2;
        ++rejected;
        altered["symbol"]=other_module[i];
        if(checked(altered))return 9;
        ++rejected;
        std::string counted=names[i];counted.push_back(char());counted.push_back('x');
        altered["symbol"]=counted;
        if(checked(altered)||altered.at("symbol").get_ref<const std::string&>().size()!=counted.size())return 3;
        ++rejected;
        counted=names[i];counted.push_back(static_cast<char>(0x80));
        altered["symbol"]=counted;
        if(checked(altered)||altered.at("symbol").get_ref<const std::string&>().back()!=static_cast<char>(0x80))return 4;
        ++rejected;
        for(unsigned k=0;k<5;++k){
            altered["symbol"]=wrong[k];
            if(checked(altered))return 5;
            ++rejected;
        }
        Json partial=Json::object();partial["name"]=names[i];
        bool threw=false;
        try{(void)cx::native_runtime_descriptor_text_is(partial.at("symbol"),actual_name);}
        catch(const Json::exception&){threw=true;}
        if(!threw||checked(partial))return 6;
        ++rejected;
        if(!checked(record)||!cx::native_runtime_descriptor_text_is(record.at("symbol"),actual_name)||
           actual_name.data()!=copied||names[i].data()!=owners[i]||
           record.at("name").get_ref<const std::string&>().data()!=stored_name||
           record.at("symbol").get_ref<const std::string&>().data()!=stored_symbol||
           record.at("name").get_ref<const std::string&>()!=names[i]||
           record.at("symbol").get_ref<const std::string&>()!=names[i])return 7;
        ++accepted;
    }
    if(accepted!=4||rejected!=20)return 8;
    return 42;
}
