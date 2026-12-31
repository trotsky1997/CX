// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <clocale>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <cstdint>
using Json=nlohmann::json;
int main(int argc,char** argv){
    if(argc!=2||!std::setlocale(LC_NUMERIC,argv[1]))return 1;
    auto parse=[](const char* text){return Json::parse(text);};
    auto bits=[](double x){return std::bit_cast<std::uint64_t>(x);};
    if(parse("1.25").get<double>()!=1.25||parse("1.25").dump()!="1.25")return 2;
    if(!Json::parse("1,25",nullptr,false).is_discarded()||parse("[1,25]")!=Json::array({1,25}))return 3;
    if(bits(parse("-0.0").get<double>())!=0x8000000000000000ULL||parse("-0.0").dump()!="-0.0")return 4;
    if(bits(parse("1.00000000000000011102230246251565404236316680908203125").get<double>())!=0x3ff0000000000000ULL||
       bits(parse("1.00000000000000011102230246251565404236316680908203126").get<double>())!=0x3ff0000000000001ULL)return 5;
    if(bits(parse("4.9406564584124654e-324").get<double>())!=1ULL)return 6;
    if(bits(parse("-1e-99999").get<double>())!=0x8000000000000000ULL)return 7;
    if(!Json::parse("1e99999",nullptr,false).is_discarded())return 8;
    if(bits(parse("1.7976931348623157e308").get<double>())!=0x7fefffffffffffffULL)return 9;
    if(Json(std::numeric_limits<double>::infinity()).dump()!="null"||Json(std::numeric_limits<double>::quiet_NaN()).dump()!="null")return 10;
    for(const char* text:{"NaN","Infinity","+1","01","1.","1e","1,2","0x1p0"})
        if(!Json::parse(text,nullptr,false).is_discarded())return 11;
    for(const char* text:{"1.25","-0.0","4.9406564584124654e-324","1.7976931348623157e308","1.0000000000000002"}){
        auto x=parse(text);if(bits(x.get<double>())!=bits(Json::parse(x.dump()).get<double>()))return 12;
    }
    // Exact order signs even when a large decimal exponent cancels mantissa placement.
    using cx::detail::json_decimal::decimal_order_negative;
    const auto negative=[](const char* text){return decimal_order_negative(text,std::char_traits<char>::length(text));};
    if(!negative("0.0001e+3")||negative("0.0001e+4")||
       !negative("1000e-4")||negative("1000e-3")||
       !negative("1e-99999999999999")||negative("1e99999999999999"))return 13;
    std::cout<<"JSON_DECIMAL_PROFILE_PASS locale="<<std::setlocale(LC_NUMERIC,nullptr)<<" cases=12 roundtrip=5\n";
    return 42;
}
