// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/json_decimal.hpp"
#include <cx/native_output.hpp>
#ifdef CX_JSON_DECIMAL_INSTALLED
#include <cstdlib>
#endif
unsigned long long raw(double d){unsigned long long n;__builtin_memcpy(&n,&d,8);return n;}
unsigned int raw(float d){unsigned int n;__builtin_memcpy(&n,&d,4);return n;}
int main(){
    using cx::detail::json_decimal::parse;
    double d=17;float f=17;
    if(!parse("1.25",4,d)||raw(d)!=0x3ff4000000000000ULL)return 1;
    if(parse("1,25",4,d)||raw(d)!=0x3ff4000000000000ULL)return 2;
    if(!parse("-0.0",4,d)||raw(d)!=0x8000000000000000ULL)return 3;
    const char lower[]="1.00000000000000011102230246251565404236316680908203125";
    const char upper[]="1.00000000000000011102230246251565404236316680908203126";
    if(!parse(lower,sizeof(lower)-1,d)||raw(d)!=0x3ff0000000000000ULL)return 4;
    if(!parse(upper,sizeof(upper)-1,d)||raw(d)!=0x3ff0000000000001ULL)return 5;
    const char tiny[]="4.9406564584124654e-324",low[]="-1e-99999",high[]="1e99999",finite[]="1.7976931348623157e308";
    if(!parse(tiny,sizeof(tiny)-1,d)||raw(d)!=1ULL)return 6;
    if(!parse(low,sizeof(low)-1,d)||raw(d)!=0x8000000000000000ULL)return 7;
    if(!parse(high,sizeof(high)-1,d)||raw(d)!=0x7ff0000000000000ULL)return 8;
    if(!parse(finite,sizeof(finite)-1,d)||raw(d)!=0x7fefffffffffffffULL)return 9;
    const char fl[]="1.000000059604644775390625",fu[]="1.000000059604644775390626";
    if(!parse(fl,sizeof(fl)-1,f)||raw(f)!=0x3f800000u)return 10;
    if(!parse(fu,sizeof(fu)-1,f)||raw(f)!=0x3f800001u)return 11;
    if(parse("x",1,f)||raw(f)!=0x3f800001u||parse("1",0,f))return 12;
#ifdef CX_JSON_DECIMAL_INSTALLED
    char* end=nullptr;
    if(raw(std::strtof("2.5",&end))!=0x40200000u||*end)return 14;
    if(raw(std::strtod("2.5",&end))!=0x4004000000000000ULL||*end)return 15;
    if(raw(std::atof("-6.25"))!=0xc019000000000000ULL)return 16;
#endif
    auto& out=cx::native::standard_output();out.text("JSON_DECIMAL_NATIVE_BRIDGE_PASS cases=12\n");
#ifdef CX_JSON_DECIMAL_INSTALLED
    out.text("selected cstdlib public aliases=3\n");
#endif
    out.flush();
    return out.good()?42:13;
}
