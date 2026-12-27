// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_language_extension.hpp"

using cx::fmt::Language;
using cx::fmt::detail::language_for_extension;
using cx::fmt::detail::extension_equal;
using cx::fmt::detail::fold_extension_ascii;
using std::string_view;
bool matches(string_view input,Language expected){
    const auto result=language_for_extension(input);
    return result.has_value() && *result==expected;
}
int main(){
    unsigned folded=0;
    for(unsigned i=0;i<256;++i){
        const unsigned char byte=static_cast<unsigned char>(i);
        const unsigned char expected=static_cast<unsigned char>(i>=65&&i<=90?i+32:i);
        if(fold_extension_ascii(byte)!=expected)return 1;
        if(expected!=byte)++folded;
        const char raw=static_cast<char>(byte);
        const char lower=static_cast<char>(expected);
        if(!extension_equal(string_view(&raw,1),string_view(&lower,1)))return 2;
        if(extension_equal(string_view(&raw,1),string_view(&lower,0)))return 3;
    }
    if(folded!=26||!matches(".C",Language::cpp)||!matches(".c",Language::c))return 4;
    struct Case { string_view lower, mixed; Language language; };
    const Case cases[]={
        {".cpp2",".CpP2",Language::cpp2},{".h2",".H2",Language::cpp2},
        {".toml",".ToML",Language::toml},{".capnp",".CaPnP",Language::capnp},
        {".json",".JSON",Language::json},{".md",".MD",Language::markdown},
        {".markdown",".MaRkDoWn",Language::markdown},
        {".cc",".CC",Language::cpp},{".cpp",".CPP",Language::cpp},
        {".cxx",".CxX",Language::cpp},{".c++",".C++",Language::cpp},
        {".h",".H",Language::cpp},{".hh",".HH",Language::cpp},
        {".hpp",".HPP",Language::cpp},{".hxx",".HxX",Language::cpp},
        {".h++",".H++",Language::cpp},{".cppm",".CpPm",Language::cpp},
        {".ixx",".IXX",Language::cpp},{".mpp",".MPP",Language::cpp}
    };
    unsigned classified=2;
    for(const auto& row:cases){
        if(!matches(row.lower,row.language)||!matches(row.mixed,row.language))return 5;
        classified+=2;
    }
    if(classified!=40)return 6;
    if(language_for_extension(string_view{}).has_value()||
       language_for_extension(".").has_value()||
       language_for_extension(".CPPX").has_value()||
       language_for_extension("cpp").has_value()||
       language_for_extension(string_view(".C\0",3)).has_value()||
       language_for_extension(string_view(".\xff",2)).has_value()||
       language_for_extension(string_view(".J\0ON",5)).has_value())return 7;
    return 42;
}
