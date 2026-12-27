// SPDX-License-Identifier: Apache-2.0
#include "cli_json_command_order.hpp"
using cx::cli::command_before_json;
using Strings=std::vector<std::string>;

static bool no_change(Strings& args){
    const auto* base=args.data();
    const auto length=args.size();
    const char* owners[8]={};
    if(length>8)return false;
    for(std::size_t i=0;i<length;++i)owners[i]=args[i].data();
    command_before_json(args);
    if(args.data()!=base||args.size()!=length)return false;
    for(std::size_t i=0;i<length;++i)if(args[i].data()!=owners[i])return false;
    return true;
}
int main(){
    Strings program={"cx"};
    if(!no_change(program)||program[0]!="cx")return 1;
    Strings all={"cx","--json","--json=false","--json=invalid"};
    if(!no_change(all)||all[1]!="--json"||all[2]!="--json=false"||all[3]!="--json=invalid")return 2;
    Strings stop={"cx","--json","--json=true","--","build","--json"};
    if(!no_change(stop)||stop[1]!="--json"||stop[2]!="--json=true"||stop[3]!="--"||stop[4]!="build"||stop[5]!="--json")return 3;
    Strings ready={"cx","build","--json","tail"};
    if(!no_change(ready)||ready[1]!="build"||ready[2]!="--json"||ready[3]!="tail")return 4;
    Strings a={"cx","--json","--json=false","--json=invalid","pkg","info","--","--json"};
    const auto* base=a.data();
    const char* owners[8]={};
    for(unsigned i=0;i<8;++i)owners[i]=a[i].data();
    command_before_json(a);
    if(a.size()!=8||a.data()!=base||a[0]!="cx"||a[1]!="pkg"||a[2]!="--json"||
       a[3]!="--json=false"||a[4]!="--json=invalid"||a[5]!="info"||a[6]!="--"||a[7]!="--json")return 5;
    const unsigned expected[]={0,4,1,2,3,5,6,7};
    for(unsigned i=0;i<8;++i)if(a[i].data()!=owners[expected[i]])return 6;
    Strings unknown={"cx","--json","--jsonX","tail"};
    command_before_json(unknown);
    if(unknown[1]!="--jsonX"||unknown[2]!="--json"||unknown[3]!="tail")return 7;
    const char binary[]={'-','-','j','s','o','n','=','\0',static_cast<char>(0x80),static_cast<char>(0xff)};
    const char nonselector[]={'-','-','j','s','o','n','\0','='};
    Strings counted={"cx",std::string(binary,sizeof(binary)),"--json",std::string(nonselector,sizeof(nonselector)),"tail"};
    const auto* binary_owner=counted[1].data();
    const auto* name_owner=counted[3].data();
    const auto* selector_owner=counted[2].data();
    command_before_json(counted);
    if(counted.size()!=5||counted[1].data()!=name_owner||counted[2].data()!=binary_owner||
       counted[3].data()!=selector_owner||counted[4]!="tail"||counted[1].size()!=sizeof(nonselector)||
       counted[2].size()!=sizeof(binary))return 8;
    for(unsigned i=0;i<sizeof(nonselector);++i)if(counted[1].data()[i]!=nonselector[i])return 9;
    for(unsigned i=0;i<sizeof(binary);++i)if(counted[2].data()[i]!=binary[i])return 10;
    Strings empty_name={"cx","--json","","tail"};
    command_before_json(empty_name);
    if(empty_name.size()!=4||!empty_name[1].empty()||empty_name[2]!="--json"||empty_name[3]!="tail")return 11;
    return 42;
}
