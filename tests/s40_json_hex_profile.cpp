// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <iostream>
#include <string>
#include <vector>
using Json=nlohmann::json;
int main(){
    try{(void)Json::parse(std::string("\"a")+char(1)+"\"");return 1;}
    catch(const Json::parse_error& error){
        if(error.id!=101||std::string(error.what()).find("<U+0001>")==std::string::npos)return 2;
    }
    try{(void)Json::from_bson(std::vector<unsigned char>{8,0,0,0,0xfe,'x',0,0});return 3;}
    catch(const Json::parse_error& error){
        if(error.id!=114||std::string(error.what()).find("Unsupported BSON record type 0xFE")==std::string::npos)return 4;
    }
    try{(void)Json::from_cbor(std::vector<unsigned char>{0xfc});return 5;}
    catch(const Json::parse_error& error){
        if(error.id!=112||std::string(error.what()).find("invalid byte: 0xFC")==std::string::npos)return 6;
    }
    std::string bytes;
    bytes.push_back('\0');bytes.push_back(char(1));bytes.push_back(char(0x1f));bytes.push_back(char(0x7f));
    bytes+="\xc3\xa9";bytes+="\xef\xbf\xbf";bytes+="\xf0\x90\x80\x80";bytes+="\xf0\x9f\x98\x80";bytes+="\xf4\x8f\xbf\xbf";
    const std::string unit="\\u0000\\u0001\\u001f\\u007f\\u00e9\\uffff\\ud800\\udc00\\ud83d\\ude00\\udbff\\udfff";
    const auto expected="\""+unit+"\"";
    const Json value=bytes;
    if(value.dump(-1,' ',true)!=expected||Json::parse(expected)!=value)return 7;
    std::string many,wire="\"";
    for(int i=0;i<256;++i){many+=bytes;wire+=unit;}
    wire+='"';
    if(Json(many).dump(-1,' ',true)!=wire||Json::parse(wire)!=Json(many))return 8;
    std::cout<<"JSON_HEX_PROFILE_PASS diagnostics=3 unicode_sequences=9 blocks=256 bytes="<<wire.size()<<"\n";
    return 42;
}
