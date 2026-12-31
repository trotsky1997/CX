// SPDX-License-Identifier: Apache-2.0
#include "cli_owned_command_kind.hpp"
using namespace cx::cli;
static bool check(const std::string& command,bool group,bool primary){
    const char* owner=command.data();
    const auto count=command.size();
    return is_group_command(command)==group&&is_primary_command(command)==primary&&
           command.data()==owner&&command.size()==count;
}
int main(){
    unsigned group_count=0,primary_count=0;
    for(const auto& name:groups){
        const std::string command(name.text,name.bytes);
        if(!check(command,true,false))return 1;
        ++group_count;
    }
    for(const auto& name:primary){
        const std::string command(name.text,name.bytes);
        if(!check(command,false,true))return 2;
        ++primary_count;
    }
    if(group_count!=11||primary_count!=24)return 3;
    if(!check("",false,false)||!check("formal",false,false)||!check("help",false,false)||
       !check("sdk-install",false,false)||!check("pkgx",false,false)||!check("strictx",false,false)||
       !check("PKG",false,false)||!check("--help",false,false))return 4;
    const char raw_group[]={'p','k','g','\0',static_cast<char>(0x80)};
    const char raw_primary[]={'s','t','r','i','c','t',static_cast<char>(0xff)};
    const std::string a(raw_group,sizeof(raw_group));
    const std::string b(raw_primary,sizeof(raw_primary));
    if(!check(a,false,false)||!check(b,false,false))return 5;
    for(unsigned i=0;i<sizeof(raw_group);++i)if(a.data()[i]!=raw_group[i])return 6;
    for(unsigned i=0;i<sizeof(raw_primary);++i)if(b.data()[i]!=raw_primary[i])return 7;
    std::string changing("pkg");
    if(!check(changing,true,false))return 8;
    changing.data()[0]='x';
    if(!check(changing,false,false)||changing!="xkg")return 9;
    return 42;
}
