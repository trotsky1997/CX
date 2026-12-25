// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main(){
    Options opt;opt.arg="cmake";Context ctx(fs::current_path(),opt);
    Scope sc;Location at{"CMakeLists.txt",4,7};
    sc.put("CMAKE_MATCH_0","retained");
    auto check=[&](const Strings& args,const string& literal,const string& expected){
        string_regex_quote(sc,args,at,ctx);assert(sc.value("out")==expected);
        const auto observed=match("^"+expected+"$",literal,at,ctx);
        assert(observed.start==0&&observed.size==literal.size());
        assert(sc.value("CMAKE_MATCH_0")=="retained");
    };
    check({"REGEX","QUOTE","out","part.","1.cpp"},"part.1.cpp",R"(part\.1\.cpp)");
    assert(match("^"+sc.value("out")+"$","partX1.cpp",at,ctx).start==string::npos);
    check({"REGEX","QUOTE","out","[]()+*^.$?|\\"},R"([]()+*^.$?|\)",R"(\[\]\(\)\+\*\^\.\$\?\|\\)");
    check({"REGEX","QUOTE","out","","a-b{c};d",""},"a-b{c};d","a-b{c};d");
    check({"REGEX","QUOTE","out",""},"","");
    auto reject=[&](const Strings& args,const string& code){
        sc.put("out","kept");bool rejected=false;
        try{string_regex_quote(sc,args,at,ctx);}catch(const internal::Failure& e){
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file&&d.at("line")==at.line&&d.at("column")==at.column);
            rejected=true;
        }
        assert(rejected&&sc.value("out")=="kept");
    };
    reject({"REGEX","QUOTE","out"},"migration-syntax");
    reject({"REGEX","QUOTE","","some"},"migration-syntax");
    reject({"REGEX","QUOTE","out",string("a\0b",3)},"migration-syntax");
}
