// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <filesystem>
#include <string>
#include <iostream>
using Json=nlohmann::json;
int main(){
    const std::string cases[]={"","a//b/\xc3\xa9","/tmp//\xf0\x9f\x98\x80",
                               std::string("a\0b",3),"/a/../b//"};
    unsigned roundtrips=0;
    for(const auto& bytes:cases){
        // Actual historical Linux C++20 conversion, independent oracle for
        // these valid UTF-8 lexical spellings including counted NUL.
        const auto prior=std::filesystem::path(std::u8string_view(
            reinterpret_cast<const char8_t*>(bytes.data()),bytes.size()));
        const auto previous=prior.u8string();
        if(std::string(previous.begin(),previous.end())!=bytes)return 1;
        const Json input=bytes;
        auto path=input.get<std::filesystem::path>();
        if(path.native()!=bytes||path.native()!=prior.native())return 2;
        const Json output=path;
        if(!output.is_string()||output.get<std::string>()!=bytes||
           Json::parse(output.dump()).get<std::filesystem::path>().native()!=bytes)return 3;
        ++roundtrips;
    }
    const Json escaped=std::filesystem::path(std::string("a\0b",3));
    if(escaped.dump()!="\"a\\u0000b\"")return 4;
    const std::string invalid("x\xff",2);
    const Json invalid_text=invalid;
    auto lexical=invalid_text.get<std::filesystem::path>();
    if(lexical.native()!=invalid||Json(lexical).get<std::string>()!=invalid)return 5;
    try{(void)Json(lexical).dump();return 6;}
    catch(const Json::type_error& error){if(error.id!=316)return 7;}
    std::filesystem::path unchanged("keep//path");
    try{Json(7).get_to(unchanged);return 8;}
    catch(const Json::type_error& error){if(error.id!=302||unchanged.native()!="keep//path")return 9;}
    std::cout<<"JSON_LINUX_PATH_PROFILE_PASS roundtrips="<<roundtrips
             <<" lexical_nul=1 invalid_utf8=1 nonstring=1\n";
    return 42;
}
