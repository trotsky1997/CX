// SPDX-License-Identifier: Apache-2.0
#include "cli_catalog_selection.hpp"
using cx::cli::catalog_selection_copy;
int main(){
    auto default_selection=catalog_selection_copy(std::string_view{});
    const char empty_source[]={'!'};
    auto empty_group=catalog_selection_copy(std::string_view(empty_source,0));
    if(!default_selection.empty()||!empty_group.empty()||default_selection.c_str()[0]||empty_group.c_str()[0])return 1;
    char selection_source[]={'b','u','i','l','d','!'};
    char group_source[]={'p','k','g','?'};
    auto selection=catalog_selection_copy(std::string_view(selection_source,5));
    auto group=catalog_selection_copy(std::string_view(group_source,3));
    if(selection.size()!=5||group.size()!=3||selection!="build"||group!="pkg"||
       selection.data()==selection_source||group.data()==group_source)return 2;
    selection_source[0]='x';group_source[0]='y';
    if(selection!="build"||group!="pkg"||selection.c_str()[5]||group.c_str()[3])return 3;
    char counted_source[]={'a','\0',static_cast<char>(0x80),static_cast<char>(0xff),'z','!'};
    auto counted=catalog_selection_copy(std::string_view(counted_source,5));
    if(counted.size()!=5||counted.data()==counted_source||counted.c_str()[5])return 4;
    for(unsigned i=0;i<5;++i)if(counted.data()[i]!=counted_source[i])return 5;
    counted_source[1]='v';counted_source[2]='q';
    if(counted.data()[1]!='\0'||counted.data()[2]!=static_cast<char>(0x80))return 6;
    char long_source[97];
    for(unsigned i=0;i<97;++i)long_source[i]=static_cast<char>(i+32);
    long_source[0]='\0';long_source[95]=static_cast<char>(0xff);
    auto long_selection=catalog_selection_copy(std::string_view(long_source,96));
    auto long_group=catalog_selection_copy(std::string_view(long_source,96));
    if(long_selection.size()!=96||long_group.size()!=96||long_selection.data()==long_source||
       long_group.data()==long_source||long_selection.data()==long_group.data()||
       long_selection.c_str()[96]||long_group.c_str()[96])return 7;
    for(unsigned i=0;i<96;++i)
        if(long_selection.data()[i]!=long_source[i]||long_group.data()[i]!=long_source[i])return 8;
    long_source[95]='x';long_selection.data()[0]='s';
    if(long_group.data()[0]!='\0'||long_group.data()[95]!=static_cast<char>(0xff)||
       long_selection.data()[95]!=static_cast<char>(0xff)||long_source[0]!='\0')return 9;
    return 42;
}
