// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#if __STDC_HOSTED__
#include <charconv>
#include <limits>
#else
#include <cx/float_parse.hpp>
#endif

namespace cx::detail::json_decimal {
#if __STDC_HOSTED__
// For a grammar-validated decimal token, compute only the sign of its
// exact base-10 order. Used solely when actual from_chars reports a
// complete out-of-range conversion. No floating approximation: an
// overflowing magnitude is >1, an underflowing magnitude is <1.
// Exponents larger than all token digits cannot be canceled by mantissa
// placement; saturating at size+1 preserves the exact sign.
inline bool decimal_order_negative(const char* text,std::size_t size) noexcept {
    std::size_t i=text[0]=='-'?1:0,integer_digits=0,digits=0,first=size;
    bool fraction=false;
    for(;i<size&&text[i]!='e'&&text[i]!='E';++i){
        if(text[i]=='.'){fraction=true;continue;}
        if(!fraction)++integer_digits;
        if(text[i]!='0'&&first==size)first=digits;
        ++digits;
    }
    if(first==size)return true;
    const bool mantissa_negative=integer_digits<=first;
    const auto mantissa=mantissa_negative?first-integer_digits+1:integer_digits-first-1;
    bool exponent_negative=false;std::size_t exponent=0;
    if(i<size){
        ++i;if(i<size&&(text[i]=='-'||text[i]=='+')){exponent_negative=text[i]=='-';++i;}
        const std::size_t cap=size+1;
        for(;i<size;++i){
            const auto digit=static_cast<std::size_t>(text[i]-'0');
            if(exponent>cap/10||(exponent==cap/10&&digit>cap%10))exponent=cap;
            else exponent=exponent*10+digit;
        }
    }
    if(mantissa_negative==exponent_negative)return mantissa_negative&&(mantissa!=0||exponent!=0);
    return mantissa_negative?mantissa>exponent:exponent>mantissa;
}
template<class T>
inline bool parse_hosted(const char* text,std::size_t size,T& result) noexcept {
    T staged=0;
    const auto converted=std::from_chars(text,text+size,staged,std::chars_format::general);
    if(converted.ptr!=text+size)return false;
    if(converted.ec==std::errc::result_out_of_range){
        // From_chars admits rounded representable subnormals. Range failure
        // with exact magnitude below one means rounded signed zero; above
        // one means signed infinity, rejected by the existing JSON finite check.
        staged=decimal_order_negative(text,size)?T(0):std::numeric_limits<T>::infinity();
        if(text[0]=='-')staged=-staged;
    }else if(converted.ec!=std::errc{})return false;
    result=staged;return true;
}
#endif
// Internal contract: lexer has validated the full JSON grammar and supplies
// its NUL-terminated contiguous token string and exact logical extent.
inline bool parse(const char* text,std::size_t size,float& result) noexcept {
    if(!text||!size||text[size]!='\0')return false;
#if __STDC_HOSTED__
    return parse_hosted(text,size,result);
#else
    char* end=nullptr;float staged=::strtof(text,&end);
    if(end!=text+size)return false;result=staged;return true;
#endif
}
inline bool parse(const char* text,std::size_t size,double& result) noexcept {
    if(!text||!size||text[size]!='\0')return false;
#if __STDC_HOSTED__
    return parse_hosted(text,size,result);
#else
    char* end=nullptr;double staged=::strtod(text,&end);
    if(end!=text+size)return false;result=staged;return true;
#endif
}
}
