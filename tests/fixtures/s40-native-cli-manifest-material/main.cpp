// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest_material.hpp"

int main(){
    std::string name("sdk-install");
    auto known=cx::cli::cli_manifest_command_path(name);
    if(known.size()!=2||known[0]!="toolchain"||known[1]!="install")return 1;
    name.data()[0]='x';
    if(known[0]!="toolchain"||known[1]!="install")return 2;
    std::string unknown("build");
    auto path=cx::cli::cli_manifest_command_path(unknown);
    if(path.size()!=1||path[0]!="build"||path[0].data()==unknown.data())return 3;
    unknown.data()[0]='x';
    if(path[0]!="build")return 4;
    std::string empty;
    auto zero=cx::cli::cli_manifest_command_path(empty);
    if(zero.size()!=1||!zero[0].empty())return 5;
    char mixed[]={'i','n','f','o','\0',static_cast<char>(0x80),static_cast<char>(0xff),'!'};
    std::string counted(mixed,7);
    auto escaped=cx::cli::cli_manifest_command_path(counted);
    if(escaped.size()!=1||escaped[0].size()!=7||escaped[0].data()==counted.data()||escaped[0].c_str()[7])return 6;
    for(unsigned i=0;i<7;++i)if(escaped[0].data()[i]!=mixed[i])return 7;
    counted.data()[0]='q';counted.data()[4]='x';
    if(escaped[0].data()[0]!='i'||escaped[0].data()[4]!='\0')return 8;
    const char marker[]={'!'};
    if(!cx::cli::cli_manifest_version_text(std::string_view{}).empty()||
       !cx::cli::cli_manifest_version_text(std::string_view(marker,0)).empty())return 9;
    char version[]={'0','.','1','\0',static_cast<char>(0x80),static_cast<char>(0xff),'!'};
    auto text=cx::cli::cli_manifest_version_text(std::string_view(version,6));
    if(text.size()!=6||text.data()==version||text.c_str()[6])return 10;
    for(unsigned i=0;i<6;++i)if(text.data()[i]!=version[i])return 11;
    version[0]='x';version[3]='!';
    if(text.data()[0]!='0'||text.data()[3]!='\0'||text.data()[4]!=static_cast<char>(0x80))return 12;
    char ordinary[]={'1','.','2','!'};
    auto plain=cx::cli::cli_manifest_version_text(std::string_view(ordinary,3));
    if(plain!="1.2"||plain.data()==ordinary)return 13;
    ordinary[0]='9';
    if(plain!="1.2")return 14;
    return 42;
}
