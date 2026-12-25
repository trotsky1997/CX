// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/batch_norm.hpp>
#include <limits>
#include <cmath>
using namespace cx::tensor;
int main() {
    auto input=tensor_test::make({1,2,1,2},{1,3,10,14});
    auto scale=tensor_test::make({2},{1,2}),bias=tensor_test::make({2},{0,1});
    auto result=batch_norm_training(input.view(),scale.view(),bias.view(),0);
    REQUIRE(result);
    REQUIRE(result->output.shape()==input.shape());
    REQUIRE(tensor_test::at(result->output.view(),{0,0,0,0})==-1);
    REQUIRE(tensor_test::at(result->output.view(),{0,0,0,1})==1);
    REQUIRE(tensor_test::at(result->output.view(),{0,1,0,0})==-1);
    REQUIRE(tensor_test::at(result->output.view(),{0,1,0,1})==3);
    REQUIRE(tensor_test::at(result->mean.view(),{0})==2);
    REQUIRE(tensor_test::at(result->mean.view(),{1})==12);
    REQUIRE(tensor_test::at(result->variance.view(),{0})==1);
    REQUIRE(tensor_test::at(result->variance.view(),{1})==4);
    auto inference=batch_norm_inference(input.view(),scale.view(),bias.view(),result->mean.view(),result->variance.view(),0);
    REQUIRE(inference);
    for(std::size_t i=0;i<4;++i) {
        auto index=index_from_linear(input.shape(),i);
        auto a=read_f32(inference->view(),index),b=read_f32(result->output.view(),index); REQUIRE(a&&b&&*a==*b);
    }
    REQUIRE(write_f32(input.view(),Shape{0,0,0,0},99));
    REQUIRE(write_f32(result->mean.view(),Shape{0},77));
    REQUIRE(tensor_test::at(result->output.view(),{0,0,0,0})==-1);
    REQUIRE(tensor_test::at(result->variance.view(),{0})==1);
    auto negative=tensor_test::make({2},{1,-1});
    REQUIRE(!batch_norm_inference(input.view(),scale.view(),bias.view(),result->mean.view(),negative.view(),0));
    REQUIRE(!batch_norm_training(input.view(),scale.view(),bias.view(),std::numeric_limits<float>::infinity()));
    // Unit: finite variance, but an ordinary sum or Welford mean can
    // erase the small residual of the opposite large samples.
    auto extreme=tensor_test::make({3,1},{1e19f,1,-1e19f});
    auto one=tensor_test::make({1},{1}),zero=tensor_test::make({1},{0});
    auto stats=batch_norm_training(extreme.view(),one.view(),zero.view(),0);
    REQUIRE(stats);
    REQUIRE(tensor_test::at(stats->mean.view(),{0})==1.f/3);
    const double expected=(2./3)/std::sqrt(2./3*static_cast<double>(1e19f)*1e19f);
    REQUIRE(std::abs(tensor_test::at(stats->output.view(),{1,0})/expected-1)<1e-6);
}
