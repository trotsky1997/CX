// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
#include <cstdint>
using Json=nlohmann::json;
using Path=cx::fs::path;
// Exact actual optional core-headers row conditions, not full SDK discovery.
static bool row_matches(const Json& h,const Path& include){
    if(h.at("available")!=true||h.at("kind")!="directory"||!cx::native_runtime_descriptor_text_is(h.at("path"),include.generic_string())||
       !h.at("headerFiles").is_number_unsigned()||h.at("headerFiles")!=25||
       !h.at("headerExtentBytes").is_number_unsigned()||h.at("headerExtentBytes")==0||
       h.at("headerExtentBytes").get<std::uint64_t>()>16ull*1024*1024)return false;
    return true;
}
static bool checked(const Json& h,const Path& include){
    try{return row_matches(h,include);}
    catch(const Json::exception&){return false;}
}
int main(){
    const Path prefix("/sdk/prefix");
    const auto include=prefix/"sysroot/usr/lib/cxc/core-headers/include";
    const auto expected=include.generic_string();
    if(expected!="/sdk/prefix/sysroot/usr/lib/cxc/core-headers/include")return 1;
    const char* owner=expected.data();
    const std::string fields[]={"available","kind","path","headerFiles","headerExtentBytes"};
    Json row=Json::object();row["available"]=true;row["kind"]="directory";row["path"]=expected;
    row["headerFiles"]=std::uint64_t{25};row["headerExtentBytes"]=std::uint64_t{1};
    const char* stored=row.at("path").get_ref<const std::string&>().data();
    unsigned accepted=0,rejected=0;
    if(!checked(row,include))return 2;
    ++accepted;
    Json altered=row;altered["headerExtentBytes"]=std::uint64_t{16ull*1024*1024};
    if(!checked(altered,include))return 3;
    ++accepted;
    altered=row;altered["path"]="/sdk/wrong";
    if(checked(altered,include))return 4;
    ++rejected;
    std::string counted=expected;counted.push_back(char());counted.push_back('x');
    altered["path"]=counted;
    if(checked(altered,include)||altered.at("path").get_ref<const std::string&>().size()!=counted.size())return 5;
    ++rejected;
    counted=expected;counted.push_back(static_cast<char>(0x80));altered["path"]=counted;
    if(checked(altered,include)||altered.at("path").get_ref<const std::string&>().back()!=static_cast<char>(0x80))return 6;
    ++rejected;
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    for(unsigned k=0;k<5;++k){
        altered["path"]=wrong[k];
        if(checked(altered,include))return 7;
        ++rejected;
    }
    altered=row;altered["available"]=false;
    if(checked(altered,include))return 8;
    ++rejected;
    altered=row;altered["kind"]="file";
    if(checked(altered,include))return 9;
    ++rejected;
    const Json wrong_counts[]={Json(std::uint64_t{24}),Json(std::uint64_t{26}),Json(25),Json("25"),Json(nullptr),Json(true)};
    altered=row;
    for(unsigned k=0;k<6;++k){
        altered["headerFiles"]=wrong_counts[k];
        if(checked(altered,include))return 10;
        ++rejected;
    }
    const Json wrong_extents[]={Json(std::uint64_t{0}),Json(std::uint64_t{16ull*1024*1024+1}),
        Json(1),Json(-1),Json("1"),Json(nullptr),Json(std::uint64_t{18446744073709551615ull})};
    altered=row;
    for(unsigned k=0;k<7;++k){
        altered["headerExtentBytes"]=wrong_extents[k];
        if(checked(altered,include))return 11;
        ++rejected;
    }
    for(unsigned missing=0;missing<5;++missing){
        Json partial=Json::object();
        for(unsigned k=0;k<5;++k)if(k!=missing)partial[fields[k]]=row.at(fields[k]);
        bool threw=false;
        try{(void)row_matches(partial,include);}catch(const Json::exception&){threw=true;}
        if(!threw||checked(partial,include))return 12;
        ++rejected;
    }
    Json unavailable=Json::object();unavailable["available"]=false;
    if(row_matches(unavailable,include))return 13;
    ++rejected;
    Json wrong_kind=Json::object();wrong_kind["available"]=true;wrong_kind["kind"]="file";
    if(row_matches(wrong_kind,include))return 14;
    ++rejected;
    if(!checked(row,include)||row.at("path").get_ref<const std::string&>().data()!=stored||
       expected.data()!=owner||row.at("path").get_ref<const std::string&>()!=expected||
       include.generic_string()!=expected||row.at("headerFiles").get<std::uint64_t>()!=25||
       row.at("headerExtentBytes").get<std::uint64_t>()!=1)return 15;
    ++accepted;
    if(accepted!=3||rejected!=30)return 16;
    return 42;
}
