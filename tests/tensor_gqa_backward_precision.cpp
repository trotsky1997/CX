// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/multihead_attention_backward.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
int main(){
    auto q=tensor_test::make({1,3,1,1},{0,0,0}),k=tensor_test::make({1,1,2,1},{0,0}),v=tensor_test::make({1,1,2,1},{2,9});
    auto seed=tensor_test::make({1,3,1,1},{1e10f,1,-1e10f});
    auto mask=tensor_test::make({2},{0,-std::numeric_limits<float>::infinity()});
    MultiheadAttentionBackwardOptions options;options.additive_mask=mask.view();options.compute_mask_gradient=true;
    // F32 outputs Q=3,K=2,V=2,mask=2 elements; 4*keys F64 workspace,
    // plus two F64 grouped dV sums and two F64 corrections. Exact budget is 132 bytes.
    options.max_bytes=132;
    auto result=take(multihead_attention_backward(q.view(),k.view(),v.view(),seed.view(),options));
    REQUIRE(tensor_test::at(result.value.view(),{0,0,0,0})==1 && tensor_test::at(result.value.view(),{0,0,1,0})==0);
    REQUIRE(tensor_test::at(result.key.view(),{0,0,0,0})==0 && tensor_test::at(result.key.view(),{0,0,1,0})==0);
    REQUIRE(result.additive_mask && tensor_test::at(result.additive_mask->view(),{0})==0 && tensor_test::at(result.additive_mask->view(),{1})==0);
    --options.max_bytes;auto budget=multihead_attention_backward(q.view(),k.view(),v.view(),seed.view(),options);
    REQUIRE(!budget && budget.error().code==ErrorCode::allocation);++options.max_bytes;
    std::stop_source stop;stop.request_stop();options.stop_token=stop.get_token();auto cancelled=multihead_attention_backward(q.view(),k.view(),v.view(),seed.view(),options);
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);options.stop_token={};
    auto nonfinite=tensor_test::make({1,3,1,1},{1,2,std::numeric_limits<float>::infinity()});auto invalid=multihead_attention_backward(q.view(),k.view(),v.view(),nonfinite.view(),options);
    REQUIRE(!invalid && invalid.error().code==ErrorCode::unsupported);
    const auto max=std::numeric_limits<float>::max();auto extreme=tensor_test::make({1,3,1,1},{max,max,max});
    auto overflow=multihead_attention_backward(q.view(),k.view(),v.view(),extreme.view(),options);
    REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow);
    REQUIRE(tensor_test::at(result.value.view(),{0,0,0,0})==1 && tensor_test::at(seed.view(),{0,1,0,0})==1);
    // Maximal F32 cancellation requires explicit residual compensation,
    // not merely F64 summation. Actual masked forward and backward consume
    // the same shared head; the seed's middle residual survives.
    auto maximal_residual=tensor_test::make({1,3,1,1},{max,1,-max});
    MultiheadAttentionOptions forward_options;forward_options.additive_mask=mask.view();
    auto forward=take(multihead_attention(q.view(),k.view(),v.view(),forward_options));
    REQUIRE(tensor_test::at(forward.view(),{0,0,0,0})==2);
    REQUIRE(tensor_test::at(forward.view(),{0,1,0,0})==2);
    auto restored=take(multihead_attention_backward(q.view(),k.view(),v.view(),maximal_residual.view(),options));
    REQUIRE(tensor_test::at(restored.value.view(),{0,0,0,0})==1);
    REQUIRE(tensor_test::at(restored.value.view(),{0,0,1,0})==0);
    REQUIRE(restored.value.view().storage.data()!=maximal_residual.view().storage.data());
    REQUIRE(write_f32(maximal_residual.view(),Shape{0,1,0,0},99));
    REQUIRE(tensor_test::at(restored.value.view(),{0,0,0,0})==1);
    std::puts("instrumentation: real masked GQA forward/backward retains maxF32 cancellation residual and independent gradient");
    // All keys excluded yields exact zero despite the large upstream values.
    auto hidden=tensor_test::make({2},{-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()});options.additive_mask=hidden.view();
    auto zero=take(multihead_attention_backward(q.view(),k.view(),v.view(),extreme.view(),options));
    REQUIRE(tensor_test::at(zero.value.view(),{0,0,0,0})==0 && tensor_test::at(zero.value.view(),{0,0,1,0})==0);
}
