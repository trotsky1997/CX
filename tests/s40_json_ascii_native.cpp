// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/json_ascii.hpp"
#include <cx/native_output.hpp>
int main(){
    unsigned int accepted=0,rejected=0;
    for(unsigned int i=0;i<256;++i){
        const bool classified=cx::detail::json_ascii_digit(static_cast<unsigned char>(i));
        bool expected=false;
        switch(i){case 48:case 49:case 50:case 51:case 52:case 53:case 54:case 55:case 56:case 57:expected=true;break;default:break;}
        if(classified!=expected)return 1;
        if(classified)++accepted;else ++rejected;
    }
    if(accepted!=10||rejected!=246)return 2;
    auto& out=cx::native::standard_output();out.text("JSON_ASCII_NATIVE_PASS bytes:").unsigned_decimal(accepted+rejected)
        .text(" accepted:").unsigned_decimal(accepted).text(" rejected:").unsigned_decimal(rejected).character('\n').flush();
    return out.good()?42:3;
}
