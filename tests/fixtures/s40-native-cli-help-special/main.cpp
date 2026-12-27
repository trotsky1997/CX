// SPDX-License-Identifier: Apache-2.0
#include "cli_help_special.hpp"
using cx::cli::HelpSpecial;
using cx::cli::classify_help_special;
using Strings=std::vector<std::string>;
static bool check(const Strings& path,HelpSpecial expected){
    const auto* base=path.data();
    const auto count=path.size();
    const char* owners[4]={};
    if(count>4)return false;
    for(std::size_t i=0;i<count;++i)owners[i]=path[i].data();
    if(classify_help_special(path)!=expected||path.size()!=count||path.data()!=base)return false;
    for(std::size_t i=0;i<count;++i)if(path[i].data()!=owners[i])return false;
    return true;
}
int main(){
    const auto none=HelpSpecial::none;
    if(!check({},none)||!check({""},none))return 1;
    if(!check({"--format=json-v2"},HelpSpecial::catalog)||!check({"--all"},HelpSpecial::all))return 2;
    if(!check({"--format=json-v2","--all"},none)||!check({"--all","--format=json-v2"},none)||
       !check({"--all","--all"},none)||!check({"build","--all"},none)||
       !check({"--format=json-v2","pkg","info"},none))return 3;
    if(!check({"--format=json-v"},none)||!check({"--format=json-v20"},none)||
       !check({"--format=JSON-v2"},none)||!check({"--all="},none)||!check({"--ALL"},none)||
       !check({"--all "},none)||!check({"pkg"},none))return 4;
    const char all_nul[]={'-','-','a','l','l','\0',static_cast<char>(0x80)};
    const char format_high[]={'-','-','f','o','r','m','a','t','=','j','s','o','n','-','v','2',static_cast<char>(0xff)};
    Strings a={std::string(all_nul,sizeof(all_nul))};
    Strings b={std::string(format_high,sizeof(format_high))};
    if(!check(a,none)||!check(b,none)||a[0].size()!=sizeof(all_nul)||b[0].size()!=sizeof(format_high))return 5;
    for(unsigned i=0;i<sizeof(all_nul);++i)if(a[0].data()[i]!=all_nul[i])return 6;
    for(unsigned i=0;i<sizeof(format_high);++i)if(b[0].data()[i]!=format_high[i])return 7;
    return 42;
}
