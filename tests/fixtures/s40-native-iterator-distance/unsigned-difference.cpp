// SPDX-License-Identifier: Apache-2.0
#include <iterator>
struct Cursor{
    using iterator_category=std::forward_iterator_tag;using difference_type=unsigned int;
    using value_type=int;using pointer=int*;using reference=int&;
    int* p;
    Cursor& operator++(){++p;return *this;}
    bool operator!=(const Cursor& x)const{return p!=x.p;}
};
int main(){int a[2]={};return std::distance(Cursor{a},Cursor{a+2});}
