// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/json_hex.hpp"
#include <cx/native_output.hpp>
int main(){
    using namespace cx::detail::json_hex;
    const char upper[]="0123456789ABCDEF",lower[]="0123456789abcdef";
    unsigned bytes=0,units=0,pairs=0;
    for(unsigned i=0;i<256;++i){
        char a[5]={'L',0,0,0,'R'},b[11]={'L',0,0,0,0,0,0,0,0,0,'R'};
        byte_upper(a+1,static_cast<unsigned char>(i));control_diagnostic(b+1,static_cast<unsigned char>(i));
        if(a[0]!='L'||a[4]!='R'||a[1]!=upper[i>>4]||a[2]!=upper[i&15]||a[3]!=0)return 1;
        if(b[0]!='L'||b[10]!='R'||b[1]!='<'||b[2]!='U'||b[3]!='+'||b[4]!='0'||b[5]!='0'||b[6]!=upper[i>>4]||b[7]!=upper[i&15]||b[8]!='>'||b[9]!=0)return 2;
        ++bytes;
    }
    for(unsigned i=0;i<65536;++i){
        char a[9]={'L',0,0,0,0,0,0,0,'R'};
        escape_unit(a+1,static_cast<unsigned short>(i));
        if(a[0]!='L'||a[8]!='R'||a[1]!='\\'||a[2]!='u'||a[3]!=lower[(i>>12)&15]||a[4]!=lower[(i>>8)&15]||a[5]!=lower[(i>>4)&15]||a[6]!=lower[i&15]||a[7]!=0)return 3;
        ++units;
    }
    unsigned short hi[]={0xd800,0xd83d,0xdbff},lo[]={0xdc00,0xde00,0xdfff};
    const char* expected[]={"\\ud800\\udc00","\\ud83d\\ude00","\\udbff\\udfff"};
    for(unsigned i=0;i<3;++i){
        char a[15]={'L',0,0,0,0,0,0,0,0,0,0,0,0,0,'R'};
        escape_pair(a+1,hi[i],lo[i]);
        if(a[0]!='L'||a[14]!='R'||a[13]!=0)return 4;
        for(unsigned k=0;k<12;++k)if(a[k+1]!=expected[i][k])return 5;
        ++pairs;
    }
    auto& out=cx::native::standard_output();
    out.text("JSON_HEX_NATIVE_PASS bytes:").unsigned_decimal(bytes).text(" units:").unsigned_decimal(units).text(" pairs:").unsigned_decimal(pairs).character('\n').flush();
    return out.good()?42:6;
}
