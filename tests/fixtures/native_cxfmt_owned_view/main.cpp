// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
using cx::fmt::detail::own_format_bytes;
using cx::fmt::detail::append_format_bytes;
int main() {
    const std::string_view nil;
    auto zero=own_format_bytes(nil);
    if(!zero.empty())return 1;
    char bytes[5]={'a','\0',static_cast<char>(255),'\t','x'};
    std::string_view view(bytes,5);
    auto owned=own_format_bytes(view);
    if(owned.size()!=5||owned.data()==bytes||owned[0]!='a'||owned[1]!=0||
       owned[2]!=static_cast<char>(255)||owned[3]!='\t'||owned[4]!='x')return 2;
    bytes[0]='b';owned[4]='y';
    if(owned[0]!='a'||bytes[4]!='x'||view[0]!='b')return 3;
    const auto* before=owned.data();
    append_format_bytes(owned,nil);
    if(owned.data()!=before||owned.size()!=5)return 4;
    append_format_bytes(owned,view);
    if(owned.size()!=10||owned[5]!='b'||owned[6]!=0||
       owned[7]!=static_cast<char>(255)||owned[8]!='\t'||owned[9]!='x')return 5;
    // Actual declaration gap operation: two selected newline owners and
    // one indent; actual adjacent-import append path preserves same bytes.
    const char nl[]={'\r','\n'};
    const std::string_view newline(nl,2);
    const auto indent=own_format_bytes(" \t");
    auto module_gap=own_format_bytes(newline)+own_format_bytes(newline)+indent;
    std::string imports_gap;
    for(unsigned i=0;i<2;++i)append_format_bytes(imports_gap,newline);
    imports_gap+=indent;
    if(module_gap!=imports_gap||module_gap.size()!=6||
       module_gap[0]!='\r'||module_gap[1]!='\n'||module_gap[2]!='\r'||
       module_gap[3]!='\n'||module_gap[4]!=' '||module_gap[5]!='\t')return 6;
    if(!own_format_bytes(std::string_view(bytes+5,0)).empty())return 7;
    return 42;
}
