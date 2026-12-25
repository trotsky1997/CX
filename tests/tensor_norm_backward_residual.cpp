// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/norm_backward.hpp>
#include <cx/tensor/nn.hpp>
#include <array>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
int main(){
    const float hi=std::numeric_limits<float>::max();
    auto seed=tensor_test::make({3},{hi,1,-hi});
    auto zeros=tensor_test::make({3},{0,0,0});
    auto ones=tensor_test::make({3},{1,1,1});
    auto ln=layer_norm_backward(zeros.view(),seed.view(),0,1);
    auto rms=rms_norm_backward(ones.view(),seed.view(),0,0);
    REQUIRE(ln&&rms);
    REQUIRE(tensor_test::near(tensor_test::at(ln->view(),{1}),2.f/3));
    REQUIRE(tensor_test::near(tensor_test::at(rms->view(),{1}),2.f/3));
    // Actual strided layer/RMS normalization forward and weighted gradients.
    auto backing=tensor_test::make({3,2},{1,1,1,1,1,1});
    auto weights=tensor_test::make({3,2},{hi,-hi,1,2,-hi,hi});
    const std::array<std::size_t,2> axes{1,0};
    auto layout=transpose(backing.layout(),axes),seed_layout=transpose(weights.layout(),axes);
    REQUIRE(layout&&seed_layout);
    TensorView input{*layout,backing.view().storage},gradient{*seed_layout,weights.view().storage};
    auto normalized=layer_norm(input,1,1);
    auto rms_forward=rms_norm(input,1,0);
    REQUIRE(normalized&&rms_forward);
    REQUIRE(tensor_test::at(normalized->view(),{0,1})==0&&tensor_test::at(rms_forward->view(),{0,1})==1);
    auto centered=layer_norm_backward(input,gradient,1,1);
    auto projected=rms_norm_backward(input,gradient,1,0);
    REQUIRE(centered&&projected);
    for(auto* result:{&*centered,&*projected}) {
        REQUIRE(tensor_test::near(tensor_test::at(result->view(),{0,1}),2.f/3));
        REQUIRE(tensor_test::near(tensor_test::at(result->view(),{1,1}),4.f/3));
        REQUIRE(result->view().storage.data()!=weights.view().storage.data());
    }
    REQUIRE(write_f32(weights.view(),Shape{1,0},99));
    REQUIRE(tensor_test::near(tensor_test::at(centered->view(),{0,1}),2.f/3));
    REQUIRE(tensor_test::near(tensor_test::at(projected->view(),{0,1}),2.f/3));
    std::stop_source stop;stop.request_stop();
    auto cancelled=rms_norm_backward(input,gradient,1,0,stop.get_token());
    REQUIRE(!cancelled&&cancelled.error().code==ErrorCode::cancelled);
    auto bad=layer_norm_backward(input,gradient,2,1);
    REQUIRE(!bad&&bad.error().code==ErrorCode::invalid_axis);
    // Preserve defined zero-epsilon zero-variance nonfinite behavior.
    auto nan=layer_norm_backward(zeros.view(),seed.view(),0,0);
    REQUIRE(nan&&std::isnan(tensor_test::at(nan->view(),{1})));
    std::puts("instrumentation: actual strided LayerNorm/RMSNorm forward and weighted VJPs retain residuals and independent gradients");
}
