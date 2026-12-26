// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_numeric_bounds.hpp>
int main(){
    int a=41;
    // Prove the addition in this CFG, independently of a helper bool.
    if(a<0)return 10;
    if(a>41)return 10;
    int answer=a+1;
    if(!cx::scalar_i32_add_allowed(a,1))return 1;
    if(cx::scalar_i32_add_allowed(2147483647,1))return 2;
    if(cx::scalar_i32_sub_allowed((-2147483647-1),1))return 3;
    if(cx::scalar_u32_add_allowed(4294967295u,1u))return 4;
    if(cx::scalar_u32_sub_allowed(0u,1u))return 5;
    if(cx::scalar_i32_from_u32_allowed(4294967295u))return 6;
    if(cx::scalar_u32_from_i32_allowed(-1))return 7;
    if(!cx::scalar_i32_in_range(a,0,42))return 8;
    if(!cx::scalar_u32_in_range(42u,0u,42u))return 9;
    return answer;
}

