// SPDX-License-Identifier: Apache-2.0
// Independent full small-width integer model. Build against the public umbrella.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string_view>
#include <initializer_list>
#if defined(CX_TEST_IMPORT_CORE)
import cx.core;
#else
#include <cx/core.hpp>
#endif
using namespace cx;
using P = BoundedNumberPolicy;

template<class T>
constexpr bool value_is(const Result<T>& r, T v) { return r && *r == v; }

constexpr bool boundaries() {
    using U = std::uint64_t;
    constexpr U max=std::numeric_limits<U>::max();
    using Window=Bounded<U,2,100>;
    auto a=*Window::make(U{80}), low=*Window::make(U{2});
    auto b=bounded_shl(a,1,P::saturate); if(!b || b->value()!=100)return false;
    auto keep=bounded_shl(a,1,P::preserve_range);if(!keep || keep->value()!=80)return false;
    if (bounded_shl(a,1) || bounded_shr(low,63) || bounded_shr(a,max))return false;
    auto floor=bounded_shr(low,63,P::saturate);if(!floor||floor->value()!=2)return false;
    auto zero=bounded_mod(a,U{8},P::preserve_range);if(!zero||zero->value()!=80)return false;
    auto reduced=bounded_mod(a,U{8},P::saturate);if(!reduced||reduced->value()!=2)return false;
    auto invalid=try_shr(U{1},64);
    return value_is(try_shr(max,63),U{1}) && value_is(try_shr(max,0),max)
        && !invalid && invalid.error().kind()==ErrorCode::invalid_shift
        && invalid.error().operation()=="try_shr"
        && !try_shr(U{1},-1) && !try_shr(-1,0)
        && !try_shr(std::uint8_t{255},8);
}
static_assert(boundaries());

template<class B>
void policy_expected(B original, int math, bool bad, ErrorCode fault, P p,const Result<B>& got) {
    if(bad) { assert(!got && got.error().kind()==fault); return; }
    if(math>=B::lower && math<=B::upper) { assert(got&&got->value()==math); return; }
    if(p==P::preserve_range)assert(got&&got->value()==original.value());
    else if(p==P::saturate)assert(got&&got->value()==(math<B::lower?B::lower:B::upper));
    else assert(!got&&got.error().kind()==(math<std::numeric_limits<typename B::value_type>::min()||
              math>std::numeric_limits<typename B::value_type>::max()?ErrorCode::overflow:ErrorCode::out_of_range));
}
int main() {
    assert(boundaries());
    using S=std::int8_t;using U=std::uint8_t;
    using SW=Bounded<S,-51,61>;using UW=Bounded<U,7,233>;
    unsigned arithmetic=0, shifts=0;
    // Signed remainder model uses mathematical wide division, never a narrow shift/mod oracle.
    for(int x=-51;x<=61;++x)for(int y=-128;y<=127;++y) {
        auto q=*SW::make(x);
        for(P p:{P::report_errors,P::preserve_range,P::saturate}) {
            int r=y?x-(x/y)*y:0;
            auto rem=bounded_mod(q,static_cast<S>(y),p);
            policy_expected(q,r,y==0,ErrorCode::division_by_zero,p,rem);++arithmetic;
        }
    }
    // The native min/-1 quotient is invalid even under the preserve and saturate policies.
    using Full=Bounded<S,-128,127>;auto min=*Full::make(-128);
    for(P p:{P::report_errors,P::preserve_range,P::saturate}) {
        auto bad=bounded_mod(min,S{-1},p);
        assert(!bad&&bad.error().kind()==ErrorCode::overflow&&bad.error().operation_id()==CoreOperation::try_mod);
    }
    // Multiplication/division by powers of two independently reference the mathematical result.
    for(int x=0;x<=255;++x)for(int k=-1;k<=9;++k) {
        bool bad=k<0||k>=8;
        int factor=1;
        for(int bit=0;!bad&&bit<k;++bit)factor*=2;
        auto u=static_cast<U>(x);
        auto r=try_shr(u,k),l=try_shl(u,k);
        if(bad)assert(!r&&!l&&r.error().kind()==ErrorCode::invalid_shift);
        else { assert(r&&*r==x/factor);
               if(x*factor<=255)assert(l&&*l==x*factor);
               else assert(!l&&l.error().kind()==ErrorCode::overflow);}
        if(auto bounded=UW::make(x); bounded)
            for(P p:{P::report_errors,P::preserve_range,P::saturate}) {
                policy_expected(*bounded,x/factor,bad,ErrorCode::invalid_shift,p,bounded_shr(*bounded,k,p));
                policy_expected(*bounded,x*factor,bad,ErrorCode::invalid_shift,p,bounded_shl(*bounded,k,p));
                shifts+=2;
            }
        ++shifts;
    }
    auto neg=*SW::make(-5);
    for(P p:{P::report_errors,P::preserve_range,P::saturate}) {
        auto a=bounded_shl(neg,0,p),b=bounded_shr(neg,0,p);
        assert(!a&&!b&&a.error().kind()==ErrorCode::invalid_shift&&b.error().kind()==ErrorCode::invalid_shift);
    }
    std::printf("numeric model: remainder=%u shift=%u 64-bit endpoints=passed\n",arithmetic,shifts);
}
