// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <cstddef>
struct Unknown {};
struct Cursor{
    using iterator_category=Unknown;using difference_type=std::ptrdiff_t;
    using value_type=int;using pointer=int*;using reference=int&;
    int* p;
    Cursor& operator++(){++p;return *this;}
    bool operator!=(const Cursor& x)const{return p!=x.p;}
};
int main(){int a[2]={};return std::distance(Cursor{a},Cursor{a+2});}
