// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <cstddef>
struct Unknown {};
struct Cursor {
    using difference_type=std::ptrdiff_t;using value_type=int;
    using pointer=int*;using reference=int&;using iterator_category=Unknown;
    int* p;
    Cursor& operator++(){++p;return *this;}
};
int main(){int a[2]={1,2};Cursor i{a};return *std::next(i).p;}
