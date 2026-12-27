// SPDX-License-Identifier: Apache-2.0
#include "cli_paths.hpp"
using cx::cli::canonical_path;
using cx::cli::canonical_command;
using cx::cli::group_usage;
using cx::cli::resolve_path;
static bool stopped(const std::string& token){
    std::vector<std::string> argv={"cx","pkg",token,"info"};
    return resolve_path(argv)==nullptr&&argv.size()==4&&argv[0]=="cx"&&
        argv[1]=="pkg"&&argv[2]==token&&argv[3]=="info";
}
int main(){
    auto known=canonical_path(std::string_view("sdk-install"));
    if(known.size()!=2||known[0]!="toolchain"||known[1]!="install")return 1;
    if(canonical_command(std::string_view("info"))!="pkg info")return 2;
    auto empty=canonical_path(std::string_view{});
    const char marker[]={'!'};
    auto zero=canonical_path(std::string_view(marker,0));
    if(empty.size()!=1||!empty[0].empty()||zero.size()!=1||!zero[0].empty())return 3;
    char raw[]={'b','u','i','l','d','!'};
    auto one=canonical_path(std::string_view(raw,5));
    if(one.size()!=1||one[0]!="build"||one[0].data()==raw||one[0].c_str()[5])return 4;
    raw[0]='x';
    if(one[0]!="build")return 5;
    char mixed[]={'i','n','f','o','\0',static_cast<char>(0x80),static_cast<char>(0xff),'!'};
    auto counted=canonical_path(std::string_view(mixed,7));
    if(counted.size()!=1||counted[0].size()!=7||counted[0].data()==mixed||counted[0].c_str()[7])return 6;
    for(unsigned i=0;i<7;++i)if(counted[0].data()[i]!=mixed[i])return 7;
    mixed[0]='q';mixed[4]='x';
    if(counted[0].data()[0]!='i'||counted[0].data()[4]!='\0')return 8;
    char pkg[]={'p','k','g','!'};
    auto usage=group_usage(std::string_view(pkg,3));
    const char expected[]="cx pkg <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n"
        "  search\n  info\n  publish\n  tree\n  why\n  fetch\n  pack\n";
    if(usage!=expected)return 9;
    pkg[0]='x';
    if(usage!=expected)return 10;
    const char empty_usage[]="cx  <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n";
    if(group_usage(std::string_view{})!=empty_usage||group_usage(std::string_view(marker,0))!=empty_usage)return 11;
    char strange[]={'p','k','g','\0',static_cast<char>(0x80),'!'};
    auto unusual=group_usage(std::string_view(strange,5));
    const char suffix[]=" <SUBCOMMAND> [OPTIONS]\n\nSUBCOMMANDS\n";
    if(unusual.size()!=3+5+sizeof(suffix)-1||unusual.data()[0]!='c'||unusual.data()[1]!='x'||unusual.data()[2]!=' '||
       unusual.c_str()[unusual.size()])return 12;
    for(unsigned i=0;i<5;++i)if(unusual.data()[3+i]!=strange[i])return 13;
    for(unsigned i=0;i<sizeof(suffix)-1;++i)if(unusual.data()[8+i]!=suffix[i])return 14;
    strange[0]='z';strange[3]='!';
    if(unusual.data()[3]!='p'||unusual.data()[6]!='\0'||unusual.data()[7]!=static_cast<char>(0x80))return 15;
    std::vector<std::string> interposed={"cx","pkg","--json","--json=false","info","--","--json"};
    const auto* route=resolve_path(interposed);
    if(route!=cx::cli::token_find_handler("info",4)||interposed.size()!=6||
       interposed[0]!="cx"||interposed[1]!="info"||interposed[2]!="--json"||
       interposed[3]!="--json=false"||interposed[4]!="--"||interposed[5]!="--json")return 16;
    std::vector<std::string> deferred={"cx","pkg","--json=invalid","info"};
    if(resolve_path(deferred)!=route||deferred.size()!=3||deferred[1]!="info"||deferred[2]!="--json=invalid")return 17;
    // The route classifier only recognizes the selector prefix; actual
    // boolean-value validation remains owned by the caller's parser.
    const char marker_json[]={'-','-','j','s','o','n','\0','!'};
    if(!stopped("--")||!stopped("--unknown")||!stopped("--jsonX")||
       !stopped(std::string(marker_json,7)))return 18;
    std::vector<std::string> missing={"cx","pkg","--json"};
    if(resolve_path(missing)!=nullptr||missing.size()!=3||missing[1]!="pkg"||missing[2]!="--json")return 19;
    std::vector<std::string> short_args={"cx","pkg"};
    if(resolve_path(short_args)!=nullptr||short_args.size()!=2||short_args[1]!="pkg")return 20;
    return 42;
}
