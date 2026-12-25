// SPDX-License-Identifier: Apache-2.0
// The model performs all 8-bit arithmetic in wider mathematical integers.
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>
#include <type_traits>
#include <vector>
#include <initializer_list>
#if defined(CX_TEST_IMPORT_CORE)
import cx.core;
#else
#include <cx/core.hpp>
#endif
using namespace cx;
static unsigned raw_checks=0,policy_checks=0,cast_checks=0,range_checks=0;

template<class T>
void raw(Result<T> actual,int expected,CoreOperation operation,bool zero=false) {
    ++raw_checks;
    if(zero) { assert(!actual&&actual.error().kind()==ErrorCode::division_by_zero); }
    else if(expected<std::numeric_limits<T>::min()||expected>std::numeric_limits<T>::max())
        assert(!actual&&actual.error().kind()==ErrorCode::overflow);
    else {assert(actual&&*actual==expected);return;}
    assert(actual.error().operation_id()==operation);
}
template<class B>
void policy(Result<B> actual,int original,int expected,BoundedNumberPolicy mode,
            CoreOperation operation,bool zero=false) {
    ++policy_checks;
    bool representable=expected>=std::numeric_limits<typename B::value_type>::min()&&
                      expected<=std::numeric_limits<typename B::value_type>::max();
    if(zero){assert(!actual&&actual.error().kind()==ErrorCode::division_by_zero&&actual.error().operation_id()==operation);return;}
    if(expected>=B::lower&&expected<=B::upper){assert(actual&&actual->value()==expected);return;}
    if(mode==BoundedNumberPolicy::saturate){assert(actual&&actual->value()==(expected<B::lower?B::lower:B::upper));return;}
    if(mode==BoundedNumberPolicy::preserve_range){assert(actual&&actual->value()==original);return;}
    assert(!actual&&actual.error().kind()==(representable?ErrorCode::out_of_range:ErrorCode::overflow));
    assert(actual.error().operation_id()==(representable?CoreOperation::bounded_make:operation));
}
template<class T,int L,int H>
void integers() {
    using B=Bounded<T,T(L),T(H)>;
    for(int x=std::numeric_limits<T>::min();x<=std::numeric_limits<T>::max();++x)
        for(int y=std::numeric_limits<T>::min();y<=std::numeric_limits<T>::max();++y) {
            T a=static_cast<T>(x),b=static_cast<T>(y);
            raw(try_add(a,b),x+y,CoreOperation::try_add);
            raw(try_sub(a,b),x-y,CoreOperation::try_sub);
            raw(try_mul(a,b),x*y,CoreOperation::try_mul);
            int q=y?x/y:0,r=y?x-q*y:0;
            raw(try_div(a,b),q,CoreOperation::try_div,y==0);
            // The remainder contract requires representable quotient.
            if(q>std::numeric_limits<T>::max())
                raw(try_mod(a,b),q,CoreOperation::try_mod);
            else raw(try_mod(a,b),r,CoreOperation::try_mod,y==0);
            auto bounded=B::make(a);if(!bounded)continue;
            for(auto mode:{BoundedNumberPolicy::report_errors,BoundedNumberPolicy::saturate,BoundedNumberPolicy::preserve_range}){
                policy(bounded_add(*bounded,b,mode),x,x+y,mode,CoreOperation::try_add);
                policy(bounded_sub(*bounded,b,mode),x,x-y,mode,CoreOperation::try_sub);
                policy(bounded_mul(*bounded,b,mode),x,x*y,mode,CoreOperation::try_mul);
                policy(bounded_div(*bounded,b,mode),x,q,mode,CoreOperation::try_div,y==0);
            }
        }
}
template<class T,class U>
void conversion(int mathematical,U source) {
    auto out=try_cast<T>(source);++cast_checks;
    if(mathematical<std::numeric_limits<T>::min()||mathematical>std::numeric_limits<T>::max())
      assert(!out&&out.error().kind()==ErrorCode::out_of_range&&out.error().operation_id()==CoreOperation::try_cast);
    else assert(out&&*out==mathematical);
}
int main(){
    integers<std::int8_t,-51,79>();integers<std::uint8_t,9,201>();
    // Full signed and unsigned 16-bit domain to both 8-bit types.
    for(int i=-32768;i<=32767;++i){
        conversion<std::int8_t>(i,static_cast<std::int16_t>(i));
        conversion<std::uint8_t>(i,static_cast<std::int16_t>(i));
    }
    for(unsigned i=0;i<=65535;++i){
        conversion<std::int8_t>(static_cast<int>(i),static_cast<std::uint16_t>(i));
        conversion<std::uint8_t>(static_cast<int>(i),static_cast<std::uint16_t>(i));
    }
    // Exact checked dynamic range: preserve constness, real referent identity,
    // all signed endpoint pairs (including negative and empty-tail).
    std::array<int,8> items{10,11,12,13,14,15,16,17};
    const auto& constant=items;
    for(int n=-2;n<=10;++n){
        auto ref=try_at(items,n);auto ro=try_at(constant,n);
        ++range_checks;
        assert(bool(ref)==(n>=0&&n<8)&&bool(ref)==bool(ro));
        if(ref){assert(&ref->get()==items.data()+n);assert(&ro->get()==items.data()+n);}
        else assert(ref.error().operation_id()==CoreOperation::try_at);
        for(int count=-2;count<=10;++count){
            auto part=slice(items,n,count);++range_checks;
            bool valid=n>=0&&count>=0&&n+count<=8;
            assert(bool(part)==valid);
            if(part){assert(part->size()==static_cast<std::size_t>(count));assert(part->data()==items.data()+n);}
            else assert(part.error().operation_id()==CoreOperation::slice);
        }
    }
    auto known=*Bounded<unsigned,1,3>::make(2);assert(&at(items,known)==items.data()+2);
    std::printf("numeric core contract: raw=%u policy=%u casts=%u ranges=%u\n",raw_checks,policy_checks,cast_checks,range_checks);
}
