// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main(){
    Options opt;opt.arg="cmake";Context ctx(fs::current_path(),opt);
    Scope sc;Location at{"CMakeLists.txt",4,7};
    auto check=[&](const Strings& args,const string& result){
        string_ascii(sc,args,at,ctx);assert(sc.value("out")==result);
    };
    check({"ASCII","65","66","67","out"},"ABC");
    check({"ASCII","32","9","10","13","out"}," \t\n\r");
    check({"ASCII","59","95","47","out"},";_/");
    check({"ASCII","1","127","out"},string("\x01\x7f",2));
    auto reject=[&](const Strings& args,const string& code){
        sc.put("out","kept");bool rejected=false;
        try{string_ascii(sc,args,at,ctx);}catch(const internal::Failure& e){
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file&&d.at("line")==at.line&&d.at("column")==at.column);rejected=true;
        }
        assert(rejected&&sc.value("out")=="kept");
    };
    reject({"ASCII","out"},"migration-syntax");
    reject({"ASCII","65",""},"migration-syntax");
    reject({"ASCII","65","0","out"},"migration-value");
    reject({"ASCII","-1","out"},"migration-value");
    reject({"ASCII","0x41","out"},"migration-value");
    reject({"ASCII","65junk","out"},"migration-value");
    reject({"ASCII","128","out"},"migration-unsupported");
    reject({"ASCII","999999999999999999999","out"},"migration-value");
}
