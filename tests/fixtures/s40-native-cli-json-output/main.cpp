// SPDX-License-Identifier: Apache-2.0
#include "cli_json_output.hpp"
using cx::cli::json_output;
using Strings=std::vector<std::string>;
static bool check(const Strings& args,bool enabled,bool invalid){
    const auto result=json_output(args);
    return result.enabled==enabled&&result.invalid==invalid;
}
int main(){
    if(!check({"cx"},false,false)||!check({"--json"},false,false))return 1;
    if(!check({"cx","--json"},true,false))return 2;
    if(!check({"cx","--json=true"},true,false)||!check({"cx","--json=1"},true,false)||
       !check({"cx","--json=on"},true,false)||!check({"cx","--json=yes"},true,false))return 3;
    if(!check({"cx","--json=false"},false,false)||!check({"cx","--json=0"},false,false)||
       !check({"cx","--json=off"},false,false)||!check({"cx","--json=no"},false,false))return 4;
    if(!check({"cx","--json="},true,true)||!check({"cx","--json=True"},true,true)||
       !check({"cx","--json= true"},true,true)||!check({"cx","--json=true=0"},true,true))return 5;
    if(!check({"cx","--json","--json=false"},false,false)||
       !check({"cx","--json=false","--json"},true,false)||
       !check({"cx","--json=no","--json=yes","--json=0"},false,false))return 6;
    if(!check({"cx","--json=bad","--json=false"},true,true)||
       !check({"cx","--json=false","--json=bad"},true,true))return 7;
    if(!check({"cx","--","--json"},false,false)||
       !check({"cx","--json","--","--json=false"},true,false)||
       !check({"cx","--json=false","--","--json=bad"},false,false))return 8;
    if(!check({"cx","--jsonX","--jsonx=false","--jsonx","build"},false,false))return 9;
    const char nul[]={'-','-','j','s','o','n','=','t','r','u','e','\0'};
    const char high[]={'-','-','j','s','o','n','=','1',static_cast<char>(0x80)};
    const char wrong[]={'-','-','j','s','o','n','\0','='};
    Strings counted={"cx",std::string(nul,sizeof(nul))};
    const char* old=counted[1].data();
    if(!check(counted,true,true)||counted[1].data()!=old||counted[1].size()!=sizeof(nul))return 10;
    for(unsigned i=0;i<sizeof(nul);++i)if(counted[1].data()[i]!=nul[i])return 11;
    if(!check({"cx",std::string(high,sizeof(high))},true,true)||
       !check({"cx",std::string(wrong,sizeof(wrong))},false,false))return 12;
    char raw[]={'o','n','!'};
    bool value=false;
    if(!cx::cli::boolean_value(std::string_view(raw,2),value)||!value)return 13;
    raw[1]=static_cast<char>(0x80);
    if(cx::cli::boolean_value(std::string_view(raw,2),value)||!value)return 14;
    return 42;
}
