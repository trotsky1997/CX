// SPDX-License-Identifier: Apache-2.0
#include "cli_json_argument.hpp"
#include <algorithm>
#include <vector>
using cx::cli::json_argument;
using Strings=std::vector<std::string>;
static bool verify(const std::string& arg,bool expected){
    const char* old=arg.data();
    const auto size=arg.size();
    const bool result=json_argument(arg);
    return result==expected&&arg.size()==size&&arg.data()==old;
}
int main(){
    if(!verify("--json",true)||!verify("--json=",true)||!verify("--json=invalid",true)||
       !verify("--json=false",true))return 1;
    if(!verify("",false)||!verify("--",false)||!verify("--jsonX",false)||
       !verify("--jsonx=1",false)||!verify("json",false)||!verify("--JSON",false))return 2;
    const char attached[]={'-','-','j','s','o','n','=','\0',static_cast<char>(0x80),static_cast<char>(0xff)};
    const char not_attached[]={'-','-','j','s','o','n','\0','='};
    const std::string a(attached,sizeof(attached));
    const std::string b(not_attached,sizeof(not_attached));
    if(!verify(a,true)||!verify(b,false))return 3;
    for(unsigned i=0;i<sizeof(attached);++i)if(a.data()[i]!=attached[i])return 4;
    for(unsigned i=0;i<sizeof(not_attached);++i)if(b.data()[i]!=not_attached[i])return 5;
    Strings all={"cx","--json","--json=bad",a};
    const auto* base=all.data();
    const char* owners[4]={};
    for(unsigned i=0;i<4;++i)owners[i]=all[i].data();
    if(!std::all_of(all.begin()+1,all.end(),json_argument)||all.data()!=base||all.size()!=4)return 6;
    for(unsigned i=0;i<4;++i)if(all[i].data()!=owners[i])return 7;
    Strings mixed={"cx","--json","build","--json=false"};
    if(std::all_of(mixed.begin()+1,mixed.end(),json_argument))return 8;
    Strings only={"cx"};
    if(!std::all_of(only.begin()+1,only.end(),json_argument))return 9;
    return 42;
}
