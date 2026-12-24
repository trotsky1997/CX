#include "tensor_test.hpp"
#include <cx/tensor/ops.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({2,1},{1,2}),b=tensor_test::make({1,3},{10,20,30});auto sum=binary(BinaryOp::add,a.view(),b.view());REQUIRE(sum);REQUIRE(sum->shape()==Shape({2,3}));REQUIRE(tensor_test::at(sum->view(),{1,2})==32);
    auto base=tensor_test::make({2,3},{1,2,3,4,5,6});auto layout=transpose(base.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);auto doubled=scale({*layout,base.view().storage},2);REQUIRE(doubled);REQUIRE(tensor_test::at(doubled->view(),{2,1})==12);
    auto scalar=full({},4);REQUIRE(scalar);auto broadcast=binary(BinaryOp::mul,a.view(),scalar->view());REQUIRE(broadcast);REQUIRE(tensor_test::at(broadcast->view(),{1,0})==8);
    auto empty=Tensor::allocate(DType::f32,{0,3});REQUIRE(empty);auto zeros=binary(BinaryOp::add,empty->view(),b.view());REQUIRE(zeros);REQUIRE(zeros->shape()==Shape({0,3}));
    auto bad=tensor_test::make({2,2},{1,2,3,4});REQUIRE(!binary(BinaryOp::add,b.view(),bad.view()));
    const auto nan=std::numeric_limits<float>::quiet_NaN();auto special=tensor_test::make({2},{nan,-1});auto relu=unary(UnaryOp::relu,special.view());REQUIRE(relu);REQUIRE(std::isnan(tensor_test::at(relu->view(),{0})));REQUIRE(tensor_test::at(relu->view(),{1})==0);
    auto minimum=binary(BinaryOp::minimum,special.view(),scalar->view());REQUIRE(minimum);REQUIRE(std::isnan(tensor_test::at(minimum->view(),{0})));
    REQUIRE(!unary(static_cast<UnaryOp>(99),a.view()));TensorView truncated{a.layout(),{}};REQUIRE(!scale(truncated,1));
}
