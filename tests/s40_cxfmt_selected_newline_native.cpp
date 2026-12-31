// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_selected_newline.hpp"

using cx::fmt::Newline;
using cx::fmt::Style;
using cx::fmt::detail::selected_newline;
using std::string_view;

bool match(string_view source,const Style&style,string_view expected) {
    const auto actual=selected_newline(source,style);
    return actual==expected && actual.size()==expected.size();
}
int main(){
    Style style;
    if(!match(string_view{},style,"\n"))return 1;
    if(!match("",style,"\n"))return 2;
    if(!match("abc",style,"\n"))return 3;
    if(!match("a\rb\r",style,"\n"))return 4;
    if(!match("\n",style,"\n"))return 5;
    if(!match("\r\n",style,"\r\n"))return 6;
    if(!match("x\ny\r\n",style,"\n"))return 7;
    if(!match("x\r\ny\n",style,"\r\n"))return 8;
    if(!match("a\rb\n",style,"\n"))return 9;
    if(!match("a\r\r\n",style,"\r\n"))return 10;
    if(!match(string_view("a\0\xff\r\n",5),style,"\r\n"))return 11;
    style.newline=Newline::lf;
    if(!match("a\r\n",style,"\n"))return 12;
    if(!match(string_view{},style,"\n"))return 13;
    style.newline=Newline::crlf;
    if(!match("a\n",style,"\r\n"))return 14;
    if(!match(string_view{},style,"\r\n"))return 15;
    style.newline=Newline::preserve;
    char input[4]={'x','\r','\n','y'};
    const auto literal=selected_newline(string_view(input,4),style);
    if(literal.data()==input+1||literal!="\r\n")return 16;
    input[1]='x';input[2]='x';
    if(literal!="\r\n" || !match(string_view(input,4),style,"\n"))return 17;
    return 42;
}
