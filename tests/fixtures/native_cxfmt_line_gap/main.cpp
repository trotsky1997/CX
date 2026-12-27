// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
using cx::fmt::detail::append_format_bytes;
// Exercise only the actual counted append operation in the existing
// layout line-gap loop; production body is unchanged except that one call.
int main(){
    for(unsigned blanks=0;blanks<=4;++blanks){
        std::string lf,crlf,empty;
        for(unsigned n=0;n<=blanks;++n){
            append_format_bytes(lf,std::string_view("\n"));
            append_format_bytes(crlf,std::string_view("\r\n"));
            append_format_bytes(empty,std::string_view());
        }
        if(lf.size()!=blanks+1||crlf.size()!=2*(blanks+1)||!empty.empty())return 1;
        for(unsigned n=0;n<=blanks;++n)
            if(lf[n]!='\n'||crlf[2*n]!='\r'||crlf[2*n+1]!='\n')return 2;
        const std::string indentation("  ");
        lf+=indentation;crlf+=indentation;empty+=indentation;
        if(lf.size()!=blanks+3||crlf.size()!=2*(blanks+1)+2||
           lf[lf.size()-2]!=' '||lf.back()!=' '||
           crlf[crlf.size()-2]!=' '||crlf.back()!=' '||empty!="  ")return 3;
    }
    return 42;
}
