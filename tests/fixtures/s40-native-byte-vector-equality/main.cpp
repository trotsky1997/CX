// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <tuple>
#include <type_traits>
#include <utility>
using Bytes=std::vector<unsigned char>;
static_assert(std::is_same<decltype(std::declval<const Bytes&>()==std::declval<const Bytes&>()),bool>::value);
// The selected SDK promises nonthrowing byte comparisons. Hosted
// standard libraries do not uniformly declare them noexcept.
#if !__STDC_HOSTED__
static_assert(noexcept(std::declval<const Bytes&>()==std::declval<const Bytes&>()));
static_assert(noexcept(std::declval<const Bytes&>()<std::declval<const Bytes&>()));
#endif
int main(){
    Bytes empty_a,empty_b,left,right;
    if(!(empty_a==empty_b))return 1;
    left.reserve(260);right.reserve(300);
    if(left.capacity()!=260||right.capacity()!=300)return 2;
    const auto* l=left.data();const auto* r=right.data();
    if(l==r||!l||!r)return 3;
    for(unsigned i=0;i<256;++i){
        left.push_back(static_cast<unsigned char>(i));
        right.push_back(static_cast<unsigned char>(i));
    }
    const Bytes& a=left;
    const Bytes& b=right;
    if(!(a==b)||!(a==a)||!(b==b)||(a==empty_a)||(empty_b==b))return 4;
    if (a < b || b < a || a < a || !(empty_a < b)) return 14;
    unsigned differences=0,restored=0;
    for(unsigned i=0;i<256;++i){
        right[i]=static_cast<unsigned char>(i^1u);
        if(a==b||b==a)return 5;
        if ((a < b) != (i < (i ^ 1u)) || (b < a) != ((i ^ 1u) < i)) return 15;
        differences+=2;
        right[i]=static_cast<unsigned char>(i);
        if(!(a==b)||!(b==a))return 6;
        restored+=2;
    }
    right.pop_back();
    if(a==b||b==a||!(b<a)||a<b)return 7;
    right.push_back(static_cast<unsigned char>(255));
    if(!(a==b)||!(b==a))return 8;
    // Exact real vendor binary tuple element shape: const byte vector,
    // wide subtype and bool subtype-presence, no substitute comparator.
    const unsigned long subtype=18446744073709551557ul,other_subtype=9223372036854775851ul;
    const bool present=true,absent=false;
    if(!(std::tie(a,subtype,present)==std::tie(b,subtype,present))||
       std::tie(a,subtype,present)==std::tie(b,other_subtype,present)||
       std::tie(a,subtype,present)==std::tie(b,subtype,absent))return 9;
    right[0]=1;
    if(std::tie(a,subtype,present)==std::tie(b,subtype,present))return 10;
    right[0]=0;
    if(!(std::tie(a,subtype,present)==std::tie(b,subtype,present)))return 11;
    if(differences!=512||restored!=512||left.size()!=256||right.size()!=256||
       left.capacity()!=260||right.capacity()!=300||left.data()!=l||right.data()!=r)return 12;
    for(unsigned i=0;i<256;++i)
        if(a[i]!=static_cast<unsigned char>(i)||b[i]!=static_cast<unsigned char>(i))return 13;
    return 42;
}
