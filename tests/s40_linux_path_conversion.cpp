// SPDX-License-Identifier: Apache-2.0
#include "../src/cx.hpp"
int main(){
    const std::string bytes="a//b/\xc3\xa9";
    if(cx::u8(cx::path(bytes))!="a/b/\xc3\xa9")return 1;
    const std::string high("x\xff",2);
    if(cx::u8(cx::path(high))!=high)return 2;
    try {auto p=cx::path(std::string("a\0b",3));(void)p;return 3;}
    catch(const cx::internal::Failure& e){if(e.code!="path")return 4;}
    return 42;
}
