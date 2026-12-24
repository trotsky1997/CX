#include "tensor_test.hpp"
#include <cx/tensor/sampling.hpp>
#include <limits>
using namespace cx::tensor;
int main(){auto logits=tensor_test::make({3},{0,0,0});SamplingOptions options;options.top_k=2;auto first=sample(logits.view(),0,options),last=sample(logits.view(),1,options);REQUIRE(first);REQUIRE(last);REQUIRE(first->id==0);REQUIRE(last->id==1);REQUIRE(first->probability==0.5);options.top_p=0.4;auto nucleus=sample(logits.view(),0.9,options);REQUIRE(nucleus);REQUIRE(nucleus->id==0);REQUIRE(nucleus->probability==1);
    const auto inf=std::numeric_limits<float>::infinity();auto special=tensor_test::make({3},{-inf,inf,inf});options={};options.top_k=1;auto top=sample(special.view(),1,options);REQUIRE(top);REQUIRE(top->id==1);REQUIRE(top->probability==1);options={};options.temperature=0;auto greedy=sample(special.view(),0.7,options);REQUIRE(greedy);REQUIRE(greedy->id==1);
    auto finite=tensor_test::make({3},{-10000,10000,0});options={};options.temperature=std::numeric_limits<double>::denorm_min();auto tiny=sample(finite.view(),1,options);REQUIRE(tiny);REQUIRE(tiny->id==1);REQUIRE(tiny->probability==1);
    auto negative=tensor_test::make({2},{-inf,-inf});REQUIRE(!sample(negative.view(),0));auto nan=tensor_test::make({1},{std::numeric_limits<float>::quiet_NaN()});REQUIRE(!sample(nan.view(),0));REQUIRE(!sample(logits.view(),-1));
}
