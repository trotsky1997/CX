#include "tensor_test.hpp"
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto layout=contiguous_layout(DType::f32,{2,3});REQUIRE(layout);REQUIRE(layout->strides==Shape({12,4}));auto bytes=required_bytes(*layout);REQUIRE(bytes&&*bytes==24);REQUIRE(is_contiguous(*layout));
    auto scalar=contiguous_layout(DType::i64,{});REQUIRE(scalar);REQUIRE(*elements({})==1);REQUIRE(*required_bytes(*scalar)==8);
    auto empty=contiguous_layout(DType::f32,{4,0,3});REQUIRE(empty);REQUIRE(*elements(empty->shape)==0);REQUIRE(*required_bytes(*empty)==0);
    REQUIRE(!elements({std::numeric_limits<std::size_t>::max(),2}));REQUIRE(!contiguous_layout(DType::u8,Shape(9,1)));
    auto selected=slice(*layout,1,0,3,2);REQUIRE(selected);REQUIRE(selected->shape==Shape({2,2}));REQUIRE(selected->strides==Shape({12,8}));
    auto transposed=transpose(*layout,std::array<std::size_t,2>{1,0});REQUIRE(transposed);REQUIRE(transposed->shape==Shape({3,2}));REQUIRE(transposed->strides==Shape({4,12}));
    auto at=locate(*layout,std::array<std::size_t,2>{1,2},24);REQUIRE(at&&*at==20);REQUIRE(!locate(*layout,std::array<std::size_t,2>{2,0},24));
    auto reshaped=reshape(*layout,{3,2});REQUIRE(reshaped);REQUIRE(reshaped->strides==Shape({8,4}));REQUIRE(!reshape(*transposed,{6}));
    auto broadcast=broadcast_shape({0,1,4},{1,3,4});REQUIRE(broadcast);REQUIRE(*broadcast==Shape({0,3,4}));REQUIRE(!broadcast_shape({2},{3}));
    REQUIRE(broadcast_index(std::array<std::size_t,3>{5,2,7},{1,3})==Shape({0,7}));REQUIRE(index_from_linear({2,3},5)==Shape({1,2}));
    Layout bad{DType::f32,{2},{},0};REQUIRE(!required_bytes(bad));REQUIRE(!locate(bad,std::array<std::size_t,1>{0},8));
    REQUIRE(!slice(*layout,2,0,1));REQUIRE(!slice(*layout,1,0,3,0));REQUIRE(!transpose(*layout,std::array<std::size_t,2>{0,0}));
}
