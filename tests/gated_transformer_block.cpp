#if defined(NDEBUG)
#undef NDEBUG
#endif
// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/gated_transformer_block.hpp"
#include "tensor_training_fixture.hpp"
#include <cassert>
#include <cmath>
#include <limits>
#include <stop_token>
#include <vector>

using namespace cx::tensor;

namespace {

using tensor_test::fixture;
float first_value(const Tensor& tensor,std::size_t index) { return tensor_test::at(tensor,index); }

void close(float a, float b) {
    assert(std::abs(a - b) < 3e-5f);
}

void numeric_block() {
    // Two query heads share one KV head. Q and K are zero, so attention
    // averages the allowed values. Output projection sums the two heads.
    auto x = fixture({1, 2, 2}, {1, 2, 3, 4});
    auto zero = fixture({2, 2}, {0, 0, 0, 0});
    auto key = fixture({2, 1}, {0, 0});
    auto value = fixture({2, 1}, {1, 0});
    auto out = fixture({2, 2}, {1, 0, 0, 1});
    auto as = fixture({2}, {2, 1});
    auto fs = fixture({2}, {1, 3});
    auto identity = fixture({2, 2}, {1, 0, 0, 1});
    GatedTransformerWeights weights{{zero.view(), key.view(), value.view(), out.view()},
        as.view(), fs.view(), {identity.view(), identity.view(), identity.view()}};
    GatedTransformerOptions options;
    options.query_heads = 2;
    options.kv_heads = 1;
    options.depth = 1;
    auto expected = [&](bool causal, GatedFeedForwardOp op) {
        float result[4];
        float v[2];
        for (int t = 0; t < 2; ++t) {
            float a = float(1 + 2*t), b = float(2 + 2*t);
            v[t] = 2*a / std::sqrt((a*a + b*b)/2 + options.epsilon);
        }
        for (int t = 0; t < 2; ++t) {
            float att = causal && t == 0 ? v[0] : (v[0]+v[1])/2;
            float a = float(1+2*t) + att, b = float(2+2*t) + att;
            float inv = 1/std::sqrt((a*a+b*b)/2 + options.epsilon);
            float u = a*inv, w = b*inv*3;
            auto activation = [&](float z) {
                if (op == GatedFeedForwardOp::swiglu) return z/(1+std::exp(-z));
                return 0.5f*z*(1+std::erf(z/std::sqrt(2.0f)));
            };
            result[2*t] = a + activation(u)*u;
            result[2*t+1] = b + activation(w)*w;
        }
        return std::vector<float>(result, result+4);
    };
    for (bool causal : {true, false}) {
        for (auto op : {GatedFeedForwardOp::swiglu, GatedFeedForwardOp::geglu}) {
            options.causal = causal;
            options.operation = op;
            auto result = gated_transformer_block(x.view(), weights, options);
            assert(result && result->view().shape() == Shape({1, 2, 2}));
            auto reference = expected(causal, op);
            for (std::size_t i = 0; i < reference.size(); ++i)
                close(first_value(*result, i), reference[i]);
        }
    }
    // Hard mask excludes the first key for the second query.
    auto mask = fixture({2, 2}, {0, 0, -std::numeric_limits<float>::infinity(), 0});
    options.additive_mask = mask.view();
    options.causal = true;
    options.operation = GatedFeedForwardOp::swiglu;
    auto masked = gated_transformer_block(x.view(), weights, options);
    assert(masked);
    auto unmasked = gated_transformer_block(x.view(), weights, options = [&] {
        auto copy = options;
        copy.additive_mask.reset();
        return copy;
    }());
    assert(unmasked);
    close(first_value(*masked, 0), first_value(*unmasked, 0));
    assert(std::abs(first_value(*masked, 2) - first_value(*unmasked, 2)) > 1e-4f);

    options.query_heads = 3;
    options.kv_heads = 2;
    auto bad_heads = gated_transformer_block(x.view(), weights, options);
    assert(!bad_heads && bad_heads.error().code == ErrorCode::invalid_shape);
    options.query_heads = 2;
    options.kv_heads = 1;
    options.epsilon = 0;
    auto bad_epsilon = gated_transformer_block(x.view(), weights, options);
    assert(!bad_epsilon && bad_epsilon.error().code == ErrorCode::invalid_data);
    options.epsilon = 1e-5f;
    auto bad_weights = weights;
    bad_weights.attention_norm = key.view();
    auto bad_scale = gated_transformer_block(x.view(), bad_weights, options);
    assert(!bad_scale && bad_scale.error().code == ErrorCode::incompatible_shape);
    options.max_workspace_bytes = 0;
    auto no_workspace = gated_transformer_block(x.view(), weights, options);
    assert(!no_workspace && no_workspace.error().code == ErrorCode::allocation);
    options.max_workspace_bytes = default_max_bytes;
    options.max_output_bytes = 0;
    auto no_output = gated_transformer_block(x.view(), weights, options);
    assert(!no_output && no_output.error().code == ErrorCode::allocation);
    std::stop_source stop;
    stop.request_stop();
    options.stop_token = stop.get_token();
    auto cancelled = gated_transformer_block(x.view(), weights, options);
    assert(!cancelled && cancelled.error().code == ErrorCode::cancelled);
}

} // namespace

int main() {
    numeric_block();
}
