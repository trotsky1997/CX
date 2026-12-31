// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <cx/json_ascii.hpp>
#include <iostream>
#include <string>
using Json=nlohmann::json;
using Pointer=Json::json_pointer;
int main(){
    unsigned accepted=0,rejected=0;
    for(unsigned i=0;i<256;++i){
        const bool got=cx::detail::json_ascii_digit(static_cast<unsigned char>(i));
        const bool want=i>=48&&i<=57;
        if(got!=want)return 1;
        if(got)++accepted;else ++rejected;
    }
    if(accepted!=10||rejected!=246)return 2;
    Json a;a[Pointer("/9")]=42;a[Pointer("/-")]=43;
    if(!a.is_array()||a.size()!=11||a.at(Pointer("/9"))!=42||a.at(Pointer("/10"))!=43)return 3;
    const auto prior=a;
    try{(void)a.at(Pointer("/01"));return 4;}catch(const Json::parse_error& error){if(error.id!=106)return 5;}
    try{(void)a.at(Pointer("/xx"));return 6;}catch(const Json::parse_error& error){if(error.id!=109)return 7;}
    try{(void)a.at(Pointer("/x"));return 20;}catch(const Json::out_of_range& error){if(error.id!=404)return 21;}
    try{(void)a.at(Pointer("/-"));return 8;}catch(const Json::out_of_range& error){if(error.id!=402)return 9;}
    if(a!=prior)return 10;
    const std::string arabic="\xd9\xa1",fullwidth="\xef\xbc\x91";
    Json u;u[Pointer("/"+arabic)]=1;
    Json v;v[Pointer("/"+fullwidth)]=2;
    if(!u.is_object()||u.at(arabic)!=1||!v.is_object()||v.at(fullwidth)!=2)return 11;
    Json object; object[Pointer("/a~1b")]=3;object[Pointer("/m~0n")]=4;
    if(!object.is_object()||object.at("a/b")!=3||object.at("m~n")!=4)return 12;
    Json non_digit;non_digit[Pointer("/a")]=5;
    if(!non_digit.is_object()||non_digit.at("a")!=5)return 13;
    Json existing=Json::object();existing[Pointer("/09")]=6;
    if(!existing.is_object()||existing.at("09")!=6)return 14;
    unsigned ascii_cases=0;
    for(unsigned i=0;i<128;++i){
        const std::string key(1,static_cast<char>(i));
        const std::string token=i==47?"~1":i==126?"~0":key;
        Json node;node[Pointer("/"+token)]=42;
        if(i>=48&&i<=57){if(!node.is_array()||node.at(i-48)!=42)return 15;}
        else if(i==45){if(!node.is_array()||node.size()!=1||node.at(0)!=42)return 16;}
        else if(!node.is_object()||node.at(key)!=42)return 17;
        if(Json::parse(node.dump())!=node)return 18;
        ++ascii_cases;
    }
    if(Json::parse(a.dump())!=a||Json::parse(u.dump())!=u||Json::parse(v.dump())!=v||Json::parse(object.dump())!=object)return 19;
    std::cout<<"JSON_POINTER_ASCII_PROFILE_PASS bytes=256 digits=10 nondigits=246 actual_ascii_pointers="<<ascii_cases<<" unicode=2 roundtrip=132\n";
    return 42;
}
