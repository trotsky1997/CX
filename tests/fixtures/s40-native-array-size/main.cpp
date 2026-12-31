// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <type_traits>
#include <cstddef>
#include "native-scoped-runtime-components.excerpt.hpp"
static_assert(std::size(cx::native_scoped_runtime_components)==15);
static_assert(7+std::size(cx::native_scoped_runtime_components)==22);
static_assert(noexcept(std::size(cx::native_scoped_runtime_components)));
static_assert(std::is_same<decltype(std::size(cx::native_scoped_runtime_components)),std::size_t>::value);
constexpr int immutable[]={3,7,42};
static_assert(std::size(immutable)==3);
constexpr char matrix[2][5]{};
static_assert(std::size(matrix)==2);
static_assert(std::size(matrix[0])==5);
static_assert(std::size("abc")==4);
int made=0,destroyed=0;
struct NonCopy {
    NonCopy() noexcept {++made;}
    NonCopy(const NonCopy&)=delete;
    ~NonCopy() noexcept {++destroyed;}
};
int main(){
    int mutable_values[4]={1,2,3,42};const int (&const_view)[4]=mutable_values;
    volatile unsigned short volatile_values[6]{};
    int nested[3][7]{};
    if(std::size(mutable_values)!=4||std::size(const_view)!=4||
       std::size(volatile_values)!=6||std::size(nested)!=3||std::size(nested[0])!=7)return 1;
    {
        NonCopy owners[3];
        if(made!=3||destroyed!=0||std::size(owners)!=3||made!=3||destroyed!=0)return 2;
    }
    if(made!=3||destroyed!=3||mutable_values[3]!=42)return 3;
    const auto actual=7+std::size(cx::native_scoped_runtime_components);
    if(actual!=22||std::size(cx::native_scoped_runtime_components)!=15)return 4;
    return 42;
}
