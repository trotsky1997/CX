#include "checked_integer_ops.hpp"
#include <cstdint>
#include <limits>
template<class T,class U>
static bool cast_case(U value,bool accepted,T expected) {
    const auto actual=cx::try_cast<T>(value);
    return accepted?actual&&*actual==expected:!actual&&
        actual.error().kind()==cx::ErrorCode::out_of_range&&actual.error().operation_id()==cx::CoreOperation::try_cast;
}
template<class T>
static bool mul_case(T a,T b,bool accepted,T expected) {
    const auto actual=cx::try_mul(a,b);
    return accepted?actual&&*actual==expected:!actual&&
        actual.error().kind()==cx::ErrorCode::overflow&&actual.error().operation_id()==cx::CoreOperation::try_mul;
}
int main(){
    using U64=std::uint64_t;
    using I64=std::int64_t;
    using U32=std::uint32_t;
    using I32=std::int32_t;
    using U16=std::uint16_t;
    using I16=std::int16_t;
    using U8=std::uint8_t;
    using I8=std::int8_t;
    constexpr U64 umax=std::numeric_limits<U64>::max();
    constexpr I64 imax=std::numeric_limits<I64>::max();
    constexpr I64 imin=std::numeric_limits<I64>::min();
    constexpr I32 i32max=std::numeric_limits<I32>::max();
    constexpr I32 i32min=std::numeric_limits<I32>::min();
    if(!cast_case<U64>(I64{0},true,0)||!cast_case<U64>(I64{42},true,42))return 1;
    if(!cast_case<U64>(I64{-1},false,0)||!cast_case<U64>(imin,false,0)||!cast_case<U64>(imax,true,static_cast<U64>(imax)))return 2;
    if(!cast_case<I64>(umax,false,0)||!cast_case<I64>(static_cast<U64>(imax),true,imax))return 3;
    if(!cast_case<I64>(static_cast<U64>(imax)+1u,false,0)||!cast_case<I64>(U32{4294967295u},true,4294967295l))return 4;
    if(!cast_case<I32>(U64{2147483647},true,i32max)||!cast_case<I32>(U64{2147483648},false,0))return 5;
    if(!cast_case<I32>(static_cast<I64>(i32min),true,i32min)||!cast_case<I32>(static_cast<I64>(i32min)-1,false,0))return 6;
    if(!cast_case<U32>(I64{4294967295l},true,4294967295u)||!cast_case<U32>(I64{4294967296l},false,0))return 7;
    if(!cast_case<U8>(I32{-1},false,0)||!cast_case<U8>(I32{255},true,255)||!cast_case<U8>(I32{256},false,0))return 8;
    if(!cast_case<I8>(U16{127},true,127)||!cast_case<I8>(U16{128},false,0))return 9;
    if(!cast_case<I16>(U8{255},true,255)||!cast_case<U16>(I8{-1},false,0))return 10;
    if(!cast_case<U16>(U8{255},true,255)||!cast_case<I16>(I8{-128},true,-128))return 11;
    if(!cast_case<I8>(I32{-128},true,-128)||!cast_case<I8>(I32{-129},false,0))return 12;
    if(!cast_case<U8>(U16{256},false,0)||!cast_case<U64>(U64{umax},true,umax))return 13;

    if(!mul_case<U64>(42,4096,true,172032)||!mul_case<U64>(0,umax,true,0)||!mul_case<U64>(umax,1,true,umax))return 14;
    if(!mul_case<U64>(umax,2,false,0)||!mul_case<U64>(umax/4096,4096,true,(umax/4096)*4096))return 15;
    if(!mul_case<U64>(umax/4096+1,4096,false,0)||!mul_case<U64>(1,umax,true,umax))return 16;
    if(!mul_case<I64>(imin,1,true,imin)||!mul_case<I64>(imin,-1,false,0)||!mul_case<I64>(-1,imin,false,0))return 17;
    if(!mul_case<I64>(imax,2,false,0)||!mul_case<I64>(imax,-1,true,-imax))return 18;
    if(!mul_case<I32>(i32min,1,true,i32min)||!mul_case<I32>(i32min,-1,false,0))return 19;
    if(!mul_case<I32>(i32max,2,false,0)||!mul_case<I32>(-2,-3,true,6)||!mul_case<I32>(-42,2,true,-84))return 20;
    if(!mul_case<I32>(2,-42,true,-84)||!mul_case<I32>(0,i32min,true,0))return 21;
    if(!mul_case<U8>(15,17,true,255)||!mul_case<U8>(16,16,false,0))return 22;
    if(!mul_case<I8>(-128,1,true,-128)||!mul_case<I8>(-128,-1,false,0)||!mul_case<I8>(-4,-5,true,20))return 23;
    if(!mul_case<U16>(255,257,true,65535)||!mul_case<U16>(256,256,false,0))return 24;
    if(!mul_case<I16>(-300,100,true,-30000)||!mul_case<I16>(-300,-200,false,0))return 25;
    return 42;
}
