#include "tensor_test.hpp"
#include <cx/tensor/sampling.hpp>
#include <limits>
#include <cmath>
#include <cstdio>
using namespace cx::tensor;
int main(){auto logits=tensor_test::make({3},{0,0,0});SamplingOptions options;options.top_k=2;auto first=sample(logits.view(),0,options),last=sample(logits.view(),1,options);REQUIRE(first);REQUIRE(last);REQUIRE(first->id==0);REQUIRE(last->id==1);REQUIRE(first->probability==0.5);options.top_p=0.4;auto nucleus=sample(logits.view(),0.9,options);REQUIRE(nucleus);REQUIRE(nucleus->id==0);REQUIRE(nucleus->probability==1);
    const auto inf=std::numeric_limits<float>::infinity();auto special=tensor_test::make({3},{-inf,inf,inf});options={};options.top_k=1;auto top=sample(special.view(),1,options);REQUIRE(top);REQUIRE(top->id==1);REQUIRE(top->probability==1);options={};options.temperature=0;auto greedy=sample(special.view(),0.7,options);REQUIRE(greedy);REQUIRE(greedy->id==1);
    auto finite=tensor_test::make({3},{-10000,10000,0});options={};options.temperature=std::numeric_limits<double>::denorm_min();auto tiny=sample(finite.view(),1,options);REQUIRE(tiny);REQUIRE(tiny->id==1);REQUIRE(tiny->probability==1);
    auto negative=tensor_test::make({2},{-inf,-inf});REQUIRE(!sample(negative.view(),0));auto nan=tensor_test::make({1},{std::numeric_limits<float>::quiet_NaN()});REQUIRE(!sample(nan.view(),0));REQUIRE(!sample(logits.view(),-1));
    // Positive representable e^-40 is smaller than an ulp at 1.
    auto tail=tensor_test::make({2},{0,-40});
    auto endpoint=sample(tail.view(),1);
    REQUIRE(endpoint);REQUIRE(endpoint->id==1);
    REQUIRE(endpoint->probability>0);
    REQUIRE(std::abs(endpoint->probability/std::exp(-40.)-1)<1e-12);
    // Actual strided owner with one zero-weight entry; endpoint must be
    // the positive tail, not the masked -infinity token.
    auto owner=tensor_test::make({6},{-40,99,0,99,-inf,99});
    TensorView strided=owner.view();strided.layout.shape[0]=3;strided.layout.strides[0]*=2;
    auto s0=sample(strided,0),s1=sample(strided,1);
    REQUIRE(s0&&s1);REQUIRE(s0->id==1);REQUIRE(s1->id==0);
    REQUIRE(std::abs(s1->probability/std::exp(-40.)-1)<1e-12);
    options={};options.top_p=.99;auto trimmed=sample(strided,1,options);
    REQUIRE(trimmed&&trimmed->id==1&&trimmed->probability==1);
    options={};options.top_k=1;auto k1=sample(strided,1,options);
    REQUIRE(k1&&k1->id==1&&k1->probability==1);
    REQUIRE(write_f32(owner.view(),Shape{0},-80));
    REQUIRE(std::abs(s1->probability/std::exp(-40.)-1)<1e-12);
    std::puts("instrumentation: actual strided sampling endpoint retains positive tail without nucleus, excludes zero weight and respects filters");
}
