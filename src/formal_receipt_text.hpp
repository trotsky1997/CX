// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace cx::formal {
using Text=std::string;
using Texts=std::vector<Text>;
using View=std::string_view;
inline View view(const Text& s)noexcept{return View(s.data(),s.size());}
inline Text copy(View s){return s.empty()?Text{}:Text(s.data(),s.size());}
inline void append(Text& dst,View s){if(!s.empty())dst.append(s.data(),s.size());}
inline void quote(Text& dst,View s) {
    const char hex[]="0123456789abcdef";dst.push_back('"');
    for(std::size_t i=0;i<s.size();++i) {
        const unsigned char c=static_cast<unsigned char>(s.data()[i]);
        if(c=='"'||c=='\\'){dst.push_back('\\');dst.push_back(static_cast<char>(c));}
        else if(c<32){dst.append("\\u00",4);dst.push_back(hex[c>>4]);dst.push_back(hex[c&15]);}
        else dst.push_back(static_cast<char>(c));
    }
    dst.push_back('"');
}
inline void number(Text& dst,std::uint64_t n) {
    char digits[20];unsigned count=0;do{digits[count++]=static_cast<char>('0'+n%10);n/=10;}while(n);
    while(count)dst.push_back(digits[--count]);
}
inline void signed_number(Text& dst,int n) {
    if(n<0){dst.push_back('-');number(dst,static_cast<std::uint64_t>(-(static_cast<std::int64_t>(n))));}
    else number(dst,static_cast<std::uint64_t>(n));
}
inline Text integer_text(int n){Text out;signed_number(out,n);return out;}
inline void key(Text& dst,const char* name) {
    if(!dst.empty()&&dst.back()!='{')dst.push_back(',');
    quote(dst,View(name));dst.push_back(':');
}
inline void text_field(Text& dst,const char* name,View value){key(dst,name);quote(dst,value);}
inline void uint_field(Text& dst,const char* name,std::uint64_t value){key(dst,name);number(dst,value);}
inline void int_field(Text& dst,const char* name,int value){key(dst,name);signed_number(dst,value);}
inline void bool_field(Text& dst,const char* name,bool value){key(dst,name);dst+=value?"true":"false";}
inline void raw_field(Text& dst,const char* name,View value){key(dst,name);append(dst,value);}
inline void text_array(Text& dst,const Texts& values) {
    dst.push_back('[');bool first=true;
    for(const auto& s:values){if(!first)dst.push_back(',');first=false;quote(dst,view(s));}
    dst.push_back(']');
}
inline void text_array_field(Text& dst,const char* name,const Texts& values){key(dst,name);text_array(dst,values);}
inline void raw_row(Text& dst,View value){if(dst.size()>1)dst.push_back(',');append(dst,value);}
}
