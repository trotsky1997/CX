#include "tensor_test.hpp"
#include <cx/tensor/loss.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto logits=tensor_test::make({2,3},{0,0,0,0,0,0});const std::array<std::size_t,2> labels{0,2};auto loss=cross_entropy(logits.view(),labels);REQUIRE(loss);REQUIRE(tensor_test::near(loss->value,std::log(3.0f)));REQUIRE(tensor_test::near(tensor_test::at(loss->gradient.view(),{0,0}),-1.0f/3));REQUIRE(tensor_test::near(tensor_test::at(loss->gradient.view(),{1,0}),1.0f/6));
    CrossEntropyOptions ignored;ignored.ignored_id=99;const std::array<std::size_t,2> partial{0,99};auto active=cross_entropy(logits.view(),partial,ignored);REQUIRE(active);REQUIRE(tensor_test::near(tensor_test::at(active->gradient.view(),{0,0}),-2.0f/3));REQUIRE(tensor_test::at(active->gradient.view(),{1,2})==0);
    auto extreme=tensor_test::make({1,2},{-1000,1000});auto stable=cross_entropy(extreme.view(),Shape{0});REQUIRE(stable);REQUIRE(stable->value==2000);REQUIRE(tensor_test::at(stable->gradient.view(),{0,0})==-1);
    const std::array<std::size_t,2> all_ignored{99,99};REQUIRE(!cross_entropy(logits.view(),all_ignored,ignored));ignored.empty_policy=EmptyLossPolicy::zero;auto zero=cross_entropy(logits.view(),all_ignored,ignored);REQUIRE(zero);REQUIRE(zero->value==0);REQUIRE(tensor_test::at(zero->gradient.view(),{0,1})==0);
    auto invalid=tensor_test::make({1,2},{0,std::numeric_limits<float>::infinity()});REQUIRE(!cross_entropy(invalid.view(),Shape{0}));REQUIRE(!cross_entropy(logits.view(),Shape{0,3}));
    auto prediction=tensor_test::make({2},{1,3}),target=tensor_test::make({2},{0,1});auto mse=mean_squared_error(prediction.view(),target.view());REQUIRE(mse);REQUIRE(mse->value==2.5f);REQUIRE(tensor_test::at(mse->gradient.view(),{0})==1);REQUIRE(tensor_test::at(mse->gradient.view(),{1})==2);auto empty=Tensor::allocate(DType::f32,{0});REQUIRE(empty);REQUIRE(!mean_squared_error(empty->view(),empty->view()));
}
