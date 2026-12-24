#include "tensor_test.hpp"
#include <array>
#include <cstring>
using namespace cx::tensor;
int main(){std::array<float,4> source{1,2,3,4};auto tensor=Tensor::from_bytes(DType::f32,{2,2},std::as_bytes(std::span(source)));REQUIRE(tensor);source[0]=99;REQUIRE(tensor_test::at(tensor->view(),{0,0})==1);
    auto copy=tensor->clone();REQUIRE(copy);REQUIRE(write_f32(copy->view(),Shape{0,0},7));REQUIRE(tensor_test::at(tensor->view(),{0,0})==1);
    auto borrowed=tensor->view();Tensor moved=std::move(*tensor);REQUIRE(tensor_test::at(borrowed,{1,1})==4);REQUIRE(moved.shape()==Shape({2,2}));
    auto layout=transpose(moved.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);auto packed=pack({*layout,moved.view().storage});REQUIRE(packed);REQUIRE(tensor_test::at(packed->view(),{0,1})==3);REQUIRE(tensor_test::at(packed->view(),{1,0})==2);
    auto empty=Tensor::allocate(DType::f32,{0,3});REQUIRE(empty);REQUIRE(empty->view().storage.empty());REQUIRE(!Tensor::allocate(DType::f32,{10},4));
    REQUIRE(!Tensor::from_bytes(DType::f32,{2},std::as_bytes(std::span(source))));
    TensorView truncated{moved.layout(),moved.view().storage.first(4)};REQUIRE(!pack(truncated));REQUIRE(!read_f32(truncated,Shape{1,1}));
    auto integer=Tensor::allocate(DType::i32,{1});REQUIRE(integer);REQUIRE(!read_f32(integer->view(),Shape{0}));REQUIRE(!write_f32(integer->view(),Shape{0},1));
}
