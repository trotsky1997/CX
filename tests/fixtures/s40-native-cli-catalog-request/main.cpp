// SPDX-License-Identifier: Apache-2.0
#include "cli_catalog_request.hpp"
#include "cli_catalog_selection.hpp"
using cx::cli::catalog_command_request;
using cx::cli::catalog_group_request;
using cx::cli::catalog_selection_copy;
using Strings=std::vector<std::string>;

int main(){
    const std::string empty;
    Strings args={"cx","build","--json"};
    auto request=catalog_command_request(args,false,false,empty);
    if(request.data()!=args[1].data()||request.size()!=5)return 1;
    auto owner=catalog_selection_copy(request);
    if(owner!="build"||owner.data()==args[1].data())return 2;
    args[1].data()[0]='x';
    if(owner!="build"||args[1]!="xuild")return 3;
    const Strings only={"cx"};
    if(!catalog_command_request(only,true,false,empty).empty()||
       !catalog_command_request(only,false,true,empty).empty()||
       !catalog_command_request(only,false,false,empty).empty())return 4;
    if(!catalog_command_request(args,true,false,empty).empty()||
       !catalog_command_request(args,false,true,empty).empty())return 5;
    std::string group("toolchain");
    if(!catalog_command_request(args,false,false,group).empty()||
       !catalog_command_request(only,false,false,group).empty())return 6;
    auto group_request=catalog_group_request(group);
    if(group_request.data()!=group.data()||group_request.size()!=9)return 7;
    auto group_owner=catalog_selection_copy(group_request);
    if(group_owner!="toolchain"||group_owner.data()==group.data())return 8;
    group.data()[0]='x';
    if(group_owner!="toolchain")return 9;
    if(!catalog_group_request(empty).empty()||!catalog_selection_copy(catalog_group_request(empty)).empty())return 10;
    const char raw[]={'r','u','n','\0',static_cast<char>(0x80),static_cast<char>(0xff),'!'};
    Strings counted={"cx",std::string(raw,6)};
    auto counted_view=catalog_command_request(counted,false,false,empty);
    if(counted_view.data()!=counted[1].data()||counted_view.size()!=6)return 11;
    auto counted_owner=catalog_selection_copy(counted_view);
    if(counted_owner.data()==counted[1].data()||counted_owner.size()!=6||counted_owner.c_str()[6])return 12;
    for(unsigned i=0;i<6;++i)if(counted_owner.data()[i]!=raw[i])return 13;
    std::string counted_group(raw,6);
    if(!catalog_command_request(counted,false,false,counted_group).empty())return 14;
    auto counted_group_owner=catalog_selection_copy(catalog_group_request(counted_group));
    if(counted_group_owner.size()!=6||counted_group_owner.data()==counted_group.data()||counted_group_owner.c_str()[6])return 15;
    for(unsigned i=0;i<6;++i)if(counted_group_owner.data()[i]!=raw[i])return 16;
    counted[1].data()[0]='q';counted_group.data()[3]='!';
    if(counted_owner.data()[0]!='r'||counted_group_owner.data()[3]!='\0'||
       counted_group_owner.data()[4]!=static_cast<char>(0x80)||counted_group_owner.data()[5]!=static_cast<char>(0xff))return 17;
    return 42;
}
