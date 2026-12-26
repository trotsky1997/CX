// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_numeric.hpp>
// Same actual header included by the generated independent mathematical
// workload. Return nonzero at the first wrong result, no hosted I/O.
int scalar_numeric_unit() {
    int i=99;unsigned int u=99u;
    if(cx::checked_add_i32(2147483647,1,i)!=cx::ScalarNumericStatus::overflow||i!=99)return 1;
    if(cx::checked_sub_i32((-2147483647-1),1,i)!=cx::ScalarNumericStatus::overflow||i!=99)return 2;
    if(cx::checked_mul_i32((-2147483647-1),-1,i)!=cx::ScalarNumericStatus::overflow||i!=99)return 3;
    if(cx::checked_div_i32(1,0,i)!=cx::ScalarNumericStatus::division_by_zero||i!=99)return 4;
    if(cx::checked_mod_i32((-2147483647-1),-1,i)!=cx::ScalarNumericStatus::overflow||i!=99)return 5;
    if(cx::checked_shl_i32(1,31,i)!=cx::ScalarNumericStatus::overflow||i!=99)return 6;
    if(cx::checked_shr_i32(-1,0,i)!=cx::ScalarNumericStatus::invalid_shift||i!=99)return 7;
    if(cx::checked_add_u32(4294967295u,1u,u)!=cx::ScalarNumericStatus::overflow||u!=99u)return 8;
    if(cx::checked_sub_u32(0u,1u,u)!=cx::ScalarNumericStatus::overflow||u!=99u)return 9;
    if(cx::checked_i32_from_u32(2147483648u,i)!=cx::ScalarNumericStatus::out_of_range||i!=99)return 10;
    if(cx::checked_u32_from_i32(-1,u)!=cx::ScalarNumericStatus::out_of_range||u!=99u)return 11;
    if(cx::bounded_add_i32(9,2,-10,10,cx::ScalarNumberPolicy::report_errors,i)!=cx::ScalarNumericStatus::out_of_range||i!=99)return 12;
    if(cx::bounded_add_i32(9,2,-10,10,cx::ScalarNumberPolicy::preserve_range,i)!=cx::ScalarNumericStatus::ok||i!=9)return 13;
    if(cx::bounded_mul_i32(-9,2,-10,10,cx::ScalarNumberPolicy::saturate,i)!=cx::ScalarNumericStatus::ok||i!=-10)return 14;
    if(cx::bounded_sub_u32(2u,5u,2u,10u,cx::ScalarNumberPolicy::saturate,u)!=cx::ScalarNumericStatus::ok||u!=2u)return 15;
    if(cx::bounded_add_i32(0,1,10,-10,cx::ScalarNumberPolicy::saturate,i)!=cx::ScalarNumericStatus::out_of_range||i!=-10)return 16;
    if(cx::checked_mul_i32(6,7,i)!=cx::ScalarNumericStatus::ok||i!=42)return 17;
    return 0;
}

