#if defined(NDEBUG)
#undef NDEBUG
#endif
// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/sequence_token_logprobs.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <span>
#include <limits>
#include <cstdio>

using namespace cx::tensor;

static Tensor make_logits() {
    const std::array<float, 6> data{0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.0f};
    auto tensor = Tensor::from_bytes(DType::f32, Shape{1, 2, 3},
        cx::Bytes(reinterpret_cast<const std::byte*>(data.data()), sizeof(data)));
    assert(tensor);
    return std::move(tensor).value();
}

static void near(float actual, float expected, float tolerance = 1e-5f) {
    assert(std::fabs(actual - expected) <= tolerance);
}

int main() {
    auto logits = make_logits();
    const std::array<std::size_t, 2> labels{1, 2};
    const auto result = sequence_token_log_probabilities(logits.view(), labels);
    assert(result);
    assert((result.value().values.shape() == Shape{1, 2}));
    assert((result.value().gradient.shape() == Shape{1, 2, 3}));
    near(read_f32(result.value().values.view(), std::array<std::size_t, 2>{0, 0}).value(),
         -std::log(3.0f));
    const float log_denom = std::log(std::exp(0.0f) + std::exp(1.0f) + std::exp(2.0f));
    near(read_f32(result.value().values.view(), std::array<std::size_t, 2>{0, 1}).value(), 2.0f - log_denom);

    // First position is padded: its output and gradient must remain zero.
    const std::array<std::uint8_t, 2> mask{0, 1};
    const std::array<float, 2> weights{100.0f, 2.0f};
    const auto masked = sequence_token_log_probabilities(logits.view(), labels, mask, weights);
    assert(masked);
    near(read_f32(masked.value().values.view(), std::array<std::size_t, 2>{0, 0}).value(), 0.0f);
    for (std::size_t c = 0; c < 3; ++c)
        near(read_f32(masked.value().gradient.view(), std::array<std::size_t, 3>{0, 0, c}).value(), 0.0f);
    near(read_f32(masked.value().gradient.view(), std::array<std::size_t, 3>{0, 1, 2}).value(),
         2.0f * (1.0f - std::exp(2.0f - log_denom)));
    const std::array<std::uint8_t,2> invalid_mask{0,2};
    auto bad_mask=sequence_token_log_probabilities(logits.view(),labels,invalid_mask);
    assert(!bad_mask && bad_mask.error().code==ErrorCode::invalid_data);
    const std::array<std::size_t,1> short_labels{1};
    auto bad_count=sequence_token_log_probabilities(logits.view(),short_labels);
    assert(!bad_count && bad_count.error().code==ErrorCode::invalid_shape);
    const std::array<std::size_t,2> excluded_label{9999,2};
    const std::array<float,2> excluded_weight{std::numeric_limits<float>::quiet_NaN(),1};
    assert(sequence_token_log_probabilities(logits.view(),excluded_label,mask,excluded_weight));
    const std::array<float,2> active_nan{1,std::numeric_limits<float>::quiet_NaN()};
    assert(!sequence_token_log_probabilities(logits.view(),labels,mask,active_nan));
    const float infinity=std::numeric_limits<float>::infinity();
    const std::array<float,3> infinite_values{infinity,infinity,0};
    auto infinite_logits=Tensor::from_bytes(DType::f32,{1,1,3},std::as_bytes(std::span(infinite_values)));
    assert(infinite_logits);
    const std::array<std::size_t,1> infinite_label{0};
    auto infinite=sequence_token_log_probabilities(infinite_logits->view(),infinite_label);
    assert(infinite);
    near(read_f32(infinite->values.view(),std::array<std::size_t,2>{0,0}).value(),-std::log(2.f));
    near(read_f32(infinite->gradient.view(),std::array<std::size_t,3>{0,0,0}).value(),.5f);
    near(read_f32(infinite->gradient.view(),std::array<std::size_t,3>{0,0,1}).value(),-.5f);
    near(read_f32(infinite->gradient.view(),std::array<std::size_t,3>{0,0,2}).value(),0);


    // Actual strided logits and log-softmax->selected token gradient pipeline.
    // The target probability of the first row rounds to 1 in F32 and F64,
    // while the second row has a tail even below unweighted F32 range.
    const std::array<float,8> tail_values{0,99,-40,99,0,99,-120,99};
    auto tail_storage=Tensor::from_bytes(DType::f32,{1,2,4},std::as_bytes(std::span(tail_values)));
    assert(tail_storage);
    TensorView strided=tail_storage->view();strided.layout.shape[2]=2;strided.layout.strides[2]*=2;
    const auto hi=std::numeric_limits<float>::max();
    const std::array<float,2> tail_weights{1e20f,hi};
    const std::array<std::size_t,2> tail_labels{0,0};
    auto direct=log_softmax(strided,2);assert(direct);
    auto stable=sequence_token_log_probabilities(strided,tail_labels,{},tail_weights);assert(stable);
    const auto lp=read_f32(stable->values.view(),Shape{0,0}).value();
    assert(lp<0&&std::abs(lp/-std::log1p(std::exp(-40.0))-1)<1e-6);
    assert(lp==read_f32(direct->view(),Shape{0,0,0}).value());
    for(std::size_t t=0;t<2;++t) {
        const double unnormalized=std::exp(t==0?-40.0:-120.0);
        const double expected=static_cast<double>(tail_weights[t])*unnormalized/(1+unnormalized);
        const float chosen=read_f32(stable->gradient.view(),Shape{0,t,0}).value();
        const float other=read_f32(stable->gradient.view(),Shape{0,t,1}).value();
        assert(chosen>0&&std::abs(chosen/expected-1)<1e-6);
        assert(other<0&&std::abs(other/-expected-1)<1e-6);
    }
    assert(stable->gradient.view().storage.data()!=strided.storage.data());
    assert(write_f32(tail_storage->view(),Shape{0,0,2},99));
    assert(read_f32(stable->values.view(),Shape{0,0}).value()==lp);
    std::puts("instrumentation: actual strided log-softmax and selected-token weighted gradient retain gap40 and gap120 tails with owning outputs");
}
