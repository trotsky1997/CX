// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest_path_supported.hpp"
using cx::cli::manifest_path_supported;
static bool check(const std::string& command,bool expected){
    const auto* owner=command.data();
    const auto count=command.size();
    return manifest_path_supported(command)==expected&&command.data()==owner&&command.size()==count;
}
int main(){
    const char* supported[]={"config","metadata","plan","build","run","check","test","lock","sync",
                             "add","remove","tree","update","why"};
    unsigned count=0;
    for(const char* name:supported){
        const std::string handler(name);
        if(!check(handler,true))return 1;
        ++count;
    }
    if(count!=14)return 2;
    const char* rejected[]={"","project","pkg","strict","formal","fmt","clean","doctor","help",
                            "runx","BUILD","--manifest-path","pkg tree","project config"};
    count=0;
    for(const char* name:rejected){
        const std::string handler(name);
        if(!check(handler,false))return 3;
        ++count;
    }
    if(count!=14)return 4;
    const char nul[]={'r','u','n','\0',static_cast<char>(0x80)};
    const char high[]={'b','u','i','l','d',static_cast<char>(0xff)};
    const std::string a(nul,sizeof(nul));
    const std::string b(high,sizeof(high));
    if(!check(a,false)||!check(b,false))return 5;
    for(unsigned i=0;i<sizeof(nul);++i)if(a.data()[i]!=nul[i])return 6;
    for(unsigned i=0;i<sizeof(high);++i)if(b.data()[i]!=high[i])return 7;
    std::string changing("run");
    if(!check(changing,true))return 8;
    changing.data()[0]='x';
    if(!check(changing,false)||changing!="xun")return 9;
    return 42;
}
