#include <compare>
#include <limits>
#include "bounded_order.hpp"

constexpr auto low=std::strong_ordering::less;
constexpr auto same=std::strong_ordering::equal;
constexpr auto high=std::strong_ordering::greater;
static_assert(low<0 && low<=0 && !(low==0) && !(low>0) && !(low>=0));
static_assert(0>low && 0>=low && !(0==low) && !(0<low) && !(0<=low));
static_assert(same==0 && 0==same && same<=0 && same>=0 && !(same<0) && !(same>0));
static_assert(high>0 && high>=0 && 0<high && 0<=high && high!=same);
static_assert(std::strong_ordering::equal==std::strong_ordering::equivalent);
static_assert((low<=>0)==low && (0<=>low)==high);
static_assert((high<=>0)==high && (0<=>high)==low);
static_assert((same<=>0)==same && (0<=>same)==same);
static_assert((1<=>2)==low && (7<=>7)==same && (2u<=>1u)==high);
static_assert(cx::detail::bounded_order(-1,1)==low);
static_assert(cx::detail::bounded_order(1u,1u)==same);
static_assert(cx::detail::bounded_order(42ull,1ull)==high);

template<class T>
static bool check_order(T a,T b) {
    const auto actual=cx::detail::bounded_order(a,b);
    const auto native=a<=>b;
    const bool lt=a<b,eq=a==b,gt=a>b;
    const auto expected=lt?low:gt?high:same;
    if(actual!=expected||native!=expected)return false;
    if((actual<0)!=lt||(actual<=0)!=(lt||eq)||(actual==0)!=eq||(actual>=0)!=(gt||eq)||(actual>0)!=gt||(actual!=0)==eq)return false;
    if((0>native)!=lt||(0>=native)!=(lt||eq)||(0==native)!=eq||(0<=native)!=(gt||eq)||(0<native)!=gt||(0!=native)==eq)return false;
    if((actual<=>0)!=expected||(0<=>native)!=(lt?high:gt?low:same))return false;
    return true;
}
int main() {
    const int signed_values[]={(-2147483647-1),-42,-1,0,1,42,2147483647};
    const unsigned unsigned_values[]={0u,1u,42u,4294967294u,4294967295u};
    const unsigned long long wide_values[]={0ull,1ull,42ull,18446744073709551614ull,18446744073709551615ull};
    for(unsigned i=0;i<7;++i)
        for(unsigned j=0;j<7;++j)
            if(!check_order(signed_values[i],signed_values[j]))return 1;
    for(unsigned i=0;i<5;++i)
        for(unsigned j=0;j<5;++j) {
            if(!check_order(unsigned_values[i],unsigned_values[j]))return 2;
            if(!check_order(wide_values[i],wide_values[j]))return 3;
        }
    return 42;
}
