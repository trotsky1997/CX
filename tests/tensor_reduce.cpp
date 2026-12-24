#include "tensor_test.hpp"
#include <cx/tensor/reduce.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto x=tensor_test::make({2,3},{1,2,3,4,5,6});auto rows=reduce(x.view(),ReduceOp::sum,1,true);REQUIRE(rows);REQUIRE(rows->shape()==Shape({2,1}));REQUIRE(tensor_test::at(rows->view(),{0,0})==6);REQUIRE(tensor_test::at(rows->view(),{1,0})==15);
    auto columns=reduce(x.view(),ReduceOp::mean,0);REQUIRE(columns);REQUIRE(columns->shape()==Shape({3}));REQUIRE(tensor_test::at(columns->view(),{2})==4.5f);
    auto all=reduce(x.view(),ReduceOp::sum);REQUIRE(all);REQUIRE(all->shape().empty());REQUIRE(tensor_test::at(all->view(),{})==21);
    auto kept=reduce(x.view(),ReduceOp::sum,std::nullopt,true);REQUIRE(kept);REQUIRE(kept->shape()==Shape({1,1}));
    auto transposed=transpose(x.layout(),std::array<std::size_t,2>{1,0});REQUIRE(transposed);auto strided=reduce({*transposed,x.view().storage},ReduceOp::sum,1);REQUIRE(strided);REQUIRE(tensor_test::at(strided->view(),{2})==9);
    auto empty=Tensor::allocate(DType::f32,{0,3});REQUIRE(empty);auto zero=reduce(empty->view(),ReduceOp::sum);REQUIRE(zero);REQUIRE(tensor_test::at(zero->view(),{})==0);REQUIRE(!reduce(empty->view(),ReduceOp::mean));auto no_groups=reduce(empty->view(),ReduceOp::mean,1);REQUIRE(no_groups);REQUIRE(no_groups->shape()==Shape({0}));
    auto nan=tensor_test::make({2},{1,std::numeric_limits<float>::quiet_NaN()});auto maximum=reduce(nan.view(),ReduceOp::maximum);REQUIRE(maximum);REQUIRE(std::isnan(tensor_test::at(maximum->view(),{})));REQUIRE(!reduce(x.view(),ReduceOp::sum,2));
}
