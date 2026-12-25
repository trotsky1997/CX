#include "tensor_test.hpp"
#include <cx/tensor/optimizer.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto parameters=tensor_test::make({2},{1,-2}),gradient=tensor_test::make({2},{0.5f,-0.25f});auto next=sgd(parameters.view(),gradient.view(),0.1f,0.2f);REQUIRE(next);REQUIRE(tensor_test::near(tensor_test::at(next->view(),{0}),0.93f));REQUIRE(tensor_test::near(tensor_test::at(next->view(),{1}),-1.935f));REQUIRE(tensor_test::at(parameters.view(),{0})==1);
    auto p=tensor_test::make({1},{1}),g=tensor_test::make({1},{1});auto optimizer=AdamW::create(p.view(),0.1f,0,0,1e-8f,0.1f);REQUIRE(optimizer);auto first=optimizer->step(p.view(),g.view());REQUIRE(first);REQUIRE(tensor_test::near(tensor_test::at(first->view(),{0}),0.89f));REQUIRE(optimizer->step_count()==1);REQUIRE(tensor_test::at(optimizer->first_moment(),{0})==1);REQUIRE(tensor_test::at(optimizer->second_moment(),{0})==1);
    auto second=optimizer->step(first->view(),g.view());REQUIRE(second);REQUIRE(tensor_test::near(tensor_test::at(second->view(),{0}),0.7811f));REQUIRE(optimizer->step_count()==2);
    auto nan=tensor_test::make({1},{std::numeric_limits<float>::quiet_NaN()});REQUIRE(!optimizer->step(second->view(),nan.view()));REQUIRE(optimizer->step_count()==2);REQUIRE(tensor_test::at(optimizer->first_moment(),{0})==1);REQUIRE(!sgd(p.view(),nan.view(),0.1f));
    REQUIRE(!AdamW::create(p.view(),0.1f,1,0.9f));REQUIRE(!AdamW::create(p.view(),0.1f,0.9f,0.999f,0));REQUIRE(!optimizer->step(parameters.view(),gradient.view()));REQUIRE(optimizer->step_count()==2);

    REQUIRE(!AdamW::from_state(tensor_test::make({1},{0}),tensor_test::make({1},{-1}),1,0.1f));
    auto zero=AdamW::from_state(tensor_test::make({1},{0}),tensor_test::make({1},{0}),0,0.1f);
    REQUIRE(zero&&zero->step_count()==0);
    auto bad_count=AdamW::from_state(tensor_test::make({1},{1}),tensor_test::make({1},{1}),0,0.1f);
    REQUIRE(!bad_count&&bad_count.error().code==ErrorCode::invalid_data);
}
