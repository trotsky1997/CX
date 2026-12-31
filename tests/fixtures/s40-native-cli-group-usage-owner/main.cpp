// SPDX-License-Identifier: Apache-2.0
#include "cli_group_usage_owner.hpp"
using cx::cli::owned_group_usage;

int main(){
    std::string group("toolchain");
    const auto* owner=group.data();
    auto usage=owned_group_usage(group);
    const char expected[]="cx toolchain <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n"
        "  show\n  list\n  install\n  verify\n  target\n  capabilities\n  pin\n";
    if(usage!=expected||group.data()!=owner||group!="toolchain"||usage.data()==owner)return 1;
    group.data()[0]='x';
    if(usage!=expected||group!="xoolchain")return 2;
    const std::string empty;
    if(owned_group_usage(empty)!="cx  <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n")return 3;
    const char raw[]={'t','o','o','l','c','h','a','i','n','\0',static_cast<char>(0x80),static_cast<char>(0xff)};
    std::string counted(raw,sizeof(raw));
    const auto* counted_owner=counted.data();
    auto strange=owned_group_usage(counted);
    const char suffix[]=" <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n";
    if(strange.size()!=3+sizeof(raw)+sizeof(suffix)-1||strange.data()==counted_owner||
       counted.data()!=counted_owner||strange.c_str()[strange.size()]||
       strange.data()[0]!='c'||strange.data()[1]!='x'||strange.data()[2]!=' ')return 4;
    for(unsigned i=0;i<sizeof(raw);++i)if(strange.data()[3+i]!=raw[i]||counted.data()[i]!=raw[i])return 5;
    for(unsigned i=0;i<sizeof(suffix)-1;++i)if(strange.data()[3+sizeof(raw)+i]!=suffix[i])return 6;
    counted.data()[0]='q';counted.data()[9]='!';
    if(strange.data()[3]!='t'||strange.data()[12]!='\0'||strange.data()[13]!=static_cast<char>(0x80)||
       strange.data()[14]!=static_cast<char>(0xff))return 7;
    return 42;
}
