// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <cstddef>
struct UnknownTag {};
struct Cursor {
    using difference_type=std::ptrdiff_t;using value_type=int;
    using pointer=int*;using reference=int&;using iterator_category=UnknownTag;
    int* p;
    Cursor& operator++(){++p;return *this;}
};
int main(){int a[2]={1,2};Cursor p{a};std::advance(p,1);return *p.p;}
