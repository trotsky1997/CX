#include "tensor_test.hpp"
#include <cx/tensor/half.hpp>
#include <array>
#include <bit>
#include <limits>
using namespace cx::tensor;
int main(){REQUIRE(float_to_half_bits(1)==0x3c00);REQUIRE(float_to_half_bits(-0.0f)==0x8000);REQUIRE(half_bits_to_float(0x3c00)==1);REQUIRE(half_bits_to_float(1)==std::ldexp(1.0f,-24));
    REQUIRE(float_to_half_bits(1.00048828125f)==0x3c00);REQUIRE(float_to_half_bits(1.00146484375f)==0x3c02);REQUIRE(std::isinf(half_bits_to_float(0x7c00)));REQUIRE(std::isnan(half_bits_to_float(0x7e01)));
    REQUIRE(float_to_bfloat16_bits(std::bit_cast<float>(std::uint32_t{0x3f808000}))==0x3f80);REQUIRE(bfloat16_bits_to_float(0x3f80)==1);
    auto input=tensor_test::make({2,3},{1,-2,3,4,5,6});auto layout=transpose(input.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);
    for(auto type:{DType::f16,DType::bf16}){auto half=convert_float({*layout,input.view().storage},type);REQUIRE(half);REQUIRE(half->shape()==Shape({3,2}));auto back=convert_float(half->view(),DType::f32);REQUIRE(back);REQUIRE(tensor_test::at(back->view(),{0,1})==4);REQUIRE(tensor_test::at(back->view(),{2,0})==3);}
    REQUIRE(!convert_float(input.view(),DType::i32));auto malformed=input.view();malformed.storage=malformed.storage.first(1);REQUIRE(!convert_float(malformed,DType::f16));
}
