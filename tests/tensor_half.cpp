#include "tensor_test.hpp"
#include <cx/tensor/half.hpp>
#include <array>
#include <bit>
#include <limits>
#include <cstring>
using namespace cx::tensor;
int main(){REQUIRE(float_to_half_bits(1)==0x3c00);REQUIRE(float_to_half_bits(-0.0f)==0x8000);REQUIRE(half_bits_to_float(0x3c00)==1);REQUIRE(half_bits_to_float(1)==std::ldexp(1.0f,-24));
    REQUIRE(float_to_half_bits(1.00048828125f)==0x3c00);REQUIRE(float_to_half_bits(1.00146484375f)==0x3c02);REQUIRE(std::isinf(half_bits_to_float(0x7c00)));REQUIRE(std::isnan(half_bits_to_float(0x7e01)));
    REQUIRE(float_to_bfloat16_bits(std::bit_cast<float>(std::uint32_t{0x3f808000}))==0x3f80);REQUIRE(bfloat16_bits_to_float(0x3f80)==1);
    auto input=tensor_test::make({2,3},{1,-2,3,4,5,6});auto layout=transpose(input.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);
    for(auto type:{DType::f16,DType::bf16}){auto half=convert_float({*layout,input.view().storage},type);REQUIRE(half);REQUIRE(half->shape()==Shape({3,2}));auto back=convert_float(half->view(),DType::f32);REQUIRE(back);REQUIRE(tensor_test::at(back->view(),{0,1})==4);REQUIRE(tensor_test::at(back->view(),{2,0})==3);}
    REQUIRE(!convert_float(input.view(),DType::i32));auto malformed=input.view();malformed.storage=malformed.storage.first(1);REQUIRE(!convert_float(malformed,DType::f16));

    // Unit: signaling NaN and signed zero retain their original bits in
    // same-dtype owned copies, while actual conversions still quiet NaNs.
    const std::array<std::uint16_t,4> fp16{0x7c01,0x8000,0xfc01,0x3c00};
    const std::array<std::uint16_t,4> bf16{0x7f81,0x8000,0xff81,0x3f80};
    for(auto type:{DType::f16,DType::bf16}){
        const auto& bits=type==DType::f16?fp16:bf16;
        auto owner=Tensor::from_bytes(type,{2,2},std::as_bytes(std::span(bits)));REQUIRE(owner);
        auto reversed_axes=transpose(owner->layout(),std::array<std::size_t,2>{1,0});REQUIRE(reversed_axes);
        auto cloned=convert_float({*reversed_axes,owner->view().storage},type,8);REQUIRE(cloned);
        const std::array<std::uint16_t,4> expected{bits[0],bits[2],bits[1],bits[3]};
        REQUIRE(std::memcmp(cloned->view().storage.data(),expected.data(),8)==0);
        auto no_budget=convert_float({*reversed_axes,owner->view().storage},type,7);REQUIRE(!no_budget&&no_budget.error().code==ErrorCode::allocation);
        auto short_view=convert_float({*reversed_axes,owner->view().storage.first(7)},type);REQUIRE(!short_view&&short_view.error().code==ErrorCode::bounds);
        // Actual native conversion -> valid owning F32 output, then mutate
        // original allocation and observe exact retained half/bfloat bits.
        auto f32=convert_float(cloned->view(),DType::f32,16);REQUIRE(f32);
        std::uint32_t quiet_nan{};std::memcpy(&quiet_nan,f32->view().storage.data(),4);
        REQUIRE((quiet_nan&0x7fc00000u)==0x7fc00000u);
        REQUIRE(std::signbit(tensor_test::at(f32->view(),{1,0})));
        REQUIRE(cloned->view().storage.data()!=owner->view().storage.data());
        REQUIRE(f32->view().storage.data()!=cloned->view().storage.data());
        std::memset(owner->view().storage.data(),0,8);
        REQUIRE(std::memcmp(cloned->view().storage.data(),expected.data(),8)==0);
        REQUIRE(tensor_test::at(f32->view(),{1,1})==1);
    }
    const std::array<std::uint32_t,2> fp32{0x7f800001u,0x80000000u};
    auto f32_owner=Tensor::from_bytes(DType::f32,{2},std::as_bytes(std::span(fp32)));REQUIRE(f32_owner);
    auto f32_clone=convert_float(f32_owner->view(),DType::f32);REQUIRE(f32_clone);
    REQUIRE(std::memcmp(f32_clone->view().storage.data(),fp32.data(),8)==0);
    std::puts("instrumentation: strided same-dtype owning conversion preserves bits through source mutation and distinct F32 conversion");
}
