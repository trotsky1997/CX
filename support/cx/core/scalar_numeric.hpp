#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar_numeric_bounds.hpp"

namespace cx {
// A concrete status, not a second aggregate Result implementation. Every
// failed operation leaves the caller-owned result scalar exactly unchanged.
enum class ScalarNumericStatus { ok, overflow, out_of_range, division_by_zero, invalid_shift, invalid_policy };
enum class ScalarNumberPolicy { report_errors, preserve_range, saturate };
inline constexpr ScalarNumericStatus checked_add_i32(int a,int b,int& out) noexcept {
    if(!scalar_i32_add_allowed(a,b))return ScalarNumericStatus::overflow;
    out=a+b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_sub_i32(int a,int b,int& out) noexcept {
    if(!scalar_i32_sub_allowed(a,b))return ScalarNumericStatus::overflow;
    out=a-b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_mul_i32(int a,int b,int& out) noexcept {
    if(a==0||b==0){out=0;return ScalarNumericStatus::ok;}
    if(a>0){
        if(b>0){if(a>2147483647/b)return ScalarNumericStatus::overflow;}
        else {if(b<(-2147483647-1)/a)return ScalarNumericStatus::overflow;}
    }else{
        if(b>0){if(a<(-2147483647-1)/b)return ScalarNumericStatus::overflow;}
        else {if(a<2147483647/b)return ScalarNumericStatus::overflow;}
    }
    out=a*b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_div_i32(int a,int b,int& out) noexcept {
    if(b==0)return ScalarNumericStatus::division_by_zero;
    if(a==(-2147483647-1)&&b==-1)return ScalarNumericStatus::overflow;
    out=a/b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_mod_i32(int a,int b,int& out) noexcept {
    if(b==0)return ScalarNumericStatus::division_by_zero;
    if(a==(-2147483647-1)&&b==-1)return ScalarNumericStatus::overflow;
    out=a%b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_shl_i32(int a,int count,int& out) noexcept {
    if(a<0||count<0||count>=32)return ScalarNumericStatus::invalid_shift;
    if(a>(2147483647>>count))return ScalarNumericStatus::overflow;
    out=static_cast<int>(static_cast<unsigned int>(a)<<count);return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_shr_i32(int a,int count,int& out) noexcept {
    if(a<0||count<0||count>=32)return ScalarNumericStatus::invalid_shift;
    out=a>>count;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_add_u32(unsigned int a,unsigned int b,unsigned int& out) noexcept {
    if(!scalar_u32_add_allowed(a,b))return ScalarNumericStatus::overflow;
    out=a+b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_sub_u32(unsigned int a,unsigned int b,unsigned int& out) noexcept {
    if(!scalar_u32_sub_allowed(a,b))return ScalarNumericStatus::overflow;
    out=a-b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_mul_u32(unsigned int a,unsigned int b,unsigned int& out) noexcept {
    if(b!=0&&a>4294967295u/b)return ScalarNumericStatus::overflow;
    out=a*b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_div_u32(unsigned int a,unsigned int b,unsigned int& out) noexcept {
    if(b==0)return ScalarNumericStatus::division_by_zero;
    out=a/b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_mod_u32(unsigned int a,unsigned int b,unsigned int& out) noexcept {
    if(b==0)return ScalarNumericStatus::division_by_zero;
    out=a%b;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_shl_u32(unsigned int a,int count,unsigned int& out) noexcept {
    if(count<0||count>=32)return ScalarNumericStatus::invalid_shift;
    if(a>(4294967295u>>count))return ScalarNumericStatus::overflow;
    out=a<<count;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_shr_u32(unsigned int a,int count,unsigned int& out) noexcept {
    if(count<0||count>=32)return ScalarNumericStatus::invalid_shift;
    out=a>>count;return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_i32_from_u32(unsigned int a,int& out) noexcept {
    if(!scalar_i32_from_u32_allowed(a))return ScalarNumericStatus::out_of_range;
    out=static_cast<int>(a);return ScalarNumericStatus::ok;
}
inline constexpr ScalarNumericStatus checked_u32_from_i32(int a,unsigned int& out) noexcept {
    if(!scalar_u32_from_i32_allowed(a))return ScalarNumericStatus::out_of_range;
    out=static_cast<unsigned int>(a);return ScalarNumericStatus::ok;
}
namespace scalar_numeric_detail {
inline constexpr bool valid_policy(ScalarNumberPolicy mode) noexcept {
    return mode==ScalarNumberPolicy::report_errors||mode==ScalarNumberPolicy::preserve_range||mode==ScalarNumberPolicy::saturate;
}
inline constexpr ScalarNumericStatus apply_i32(int original,int candidate,int lower,int upper,
    ScalarNumericStatus status,bool below,ScalarNumberPolicy mode,int& out) noexcept {
    if(status==ScalarNumericStatus::ok){
        if(scalar_i32_in_range(candidate,lower,upper)){out=candidate;return status;}
        below=candidate<lower;status=ScalarNumericStatus::out_of_range;
    }
    if(mode==ScalarNumberPolicy::preserve_range){out=original;return ScalarNumericStatus::ok;}
    if(mode==ScalarNumberPolicy::saturate){out=below?lower:upper;return ScalarNumericStatus::ok;}
    return status;
}
inline constexpr ScalarNumericStatus apply_u32(unsigned int original,unsigned int candidate,unsigned int lower,unsigned int upper,
    ScalarNumericStatus status,bool below,ScalarNumberPolicy mode,unsigned int& out) noexcept {
    if(status==ScalarNumericStatus::ok){
        if(scalar_u32_in_range(candidate,lower,upper)){out=candidate;return status;}
        below=candidate<lower;status=ScalarNumericStatus::out_of_range;
    }
    if(mode==ScalarNumberPolicy::preserve_range){out=original;return ScalarNumericStatus::ok;}
    if(mode==ScalarNumberPolicy::saturate){out=below?lower:upper;return ScalarNumericStatus::ok;}
    return status;
}
}
inline constexpr ScalarNumericStatus bounded_add_i32(int value,int rhs,int lower,int upper,ScalarNumberPolicy mode,int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_i32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    int candidate=0;auto status=checked_add_i32(value,rhs,candidate);
    return scalar_numeric_detail::apply_i32(value,candidate,lower,upper,status,rhs<0,mode,out);
}
inline constexpr ScalarNumericStatus bounded_sub_i32(int value,int rhs,int lower,int upper,ScalarNumberPolicy mode,int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_i32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    int candidate=0;auto status=checked_sub_i32(value,rhs,candidate);
    return scalar_numeric_detail::apply_i32(value,candidate,lower,upper,status,rhs>0,mode,out);
}
inline constexpr ScalarNumericStatus bounded_mul_i32(int value,int rhs,int lower,int upper,ScalarNumberPolicy mode,int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_i32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    int candidate=0;auto status=checked_mul_i32(value,rhs,candidate);
    return scalar_numeric_detail::apply_i32(value,candidate,lower,upper,status,(value<0)!=(rhs<0),mode,out);
}
inline constexpr ScalarNumericStatus bounded_add_u32(unsigned int value,unsigned int rhs,unsigned int lower,unsigned int upper,ScalarNumberPolicy mode,unsigned int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_u32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    unsigned int candidate=0;auto status=checked_add_u32(value,rhs,candidate);
    return scalar_numeric_detail::apply_u32(value,candidate,lower,upper,status,false,mode,out);
}
inline constexpr ScalarNumericStatus bounded_sub_u32(unsigned int value,unsigned int rhs,unsigned int lower,unsigned int upper,ScalarNumberPolicy mode,unsigned int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_u32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    unsigned int candidate=0;auto status=checked_sub_u32(value,rhs,candidate);
    return scalar_numeric_detail::apply_u32(value,candidate,lower,upper,status,true,mode,out);
}
inline constexpr ScalarNumericStatus bounded_mul_u32(unsigned int value,unsigned int rhs,unsigned int lower,unsigned int upper,ScalarNumberPolicy mode,unsigned int& out) noexcept {
    if(!scalar_numeric_detail::valid_policy(mode))return ScalarNumericStatus::invalid_policy;
    if(!scalar_u32_in_range(value,lower,upper))return ScalarNumericStatus::out_of_range;
    unsigned int candidate=0;auto status=checked_mul_u32(value,rhs,candidate);
    return scalar_numeric_detail::apply_u32(value,candidate,lower,upper,status,false,mode,out);
}
// Reject implicit narrowing/mixed operands at the concrete public boundary;
// the exact non-template overload wins for the specified scalar types.
#define CX_SCALAR_NUMERIC_EXACT_BINARY(name) \
template<class A,class B,class O> ScalarNumericStatus name(A,B,O&)=delete;
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_add_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_sub_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_mul_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_div_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_mod_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_shl_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_shr_i32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_add_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_sub_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_mul_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_div_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_mod_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_shl_u32)
CX_SCALAR_NUMERIC_EXACT_BINARY(checked_shr_u32)
#undef CX_SCALAR_NUMERIC_EXACT_BINARY
template<class A,class O> ScalarNumericStatus checked_i32_from_u32(A,O&)=delete;
template<class A,class O> ScalarNumericStatus checked_u32_from_i32(A,O&)=delete;
#define CX_SCALAR_NUMERIC_EXACT_POLICY(name) \
template<class A,class B,class L,class H,class P,class O> ScalarNumericStatus name(A,B,L,H,P,O&)=delete;
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_add_i32)
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_sub_i32)
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_mul_i32)
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_add_u32)
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_sub_u32)
CX_SCALAR_NUMERIC_EXACT_POLICY(bounded_mul_u32)
#undef CX_SCALAR_NUMERIC_EXACT_POLICY
} // namespace cx

