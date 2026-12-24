// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/transformer_block.hpp>
#include <cmath>
#include <limits>
#include <stop_token>

using namespace cx::tensor;

int main() {
    auto x = tensor_test::make({1,2,2}, {1,0,0,1});
    auto identity = tensor_test::make({2,2}, {1,0,0,1});
    auto zero = tensor_test::make({2,2}, {0,0,0,0});
    TransformerAttentionWeights weights{zero.view(), zero.view(), identity.view(), identity.view()};
    TransformerBlockOptions options;
    options.depth = 2;
    options.epsilon = 1e-5f;
    auto causal = transformer_block(x.view(), weights, options);
    REQUIRE(causal);
    REQUIRE(causal->shape() == Shape({1,2,2}));
    const float norm = 1.0f / std::sqrt(0.5f + options.epsilon);
    auto close = [](float a, float b) { return std::abs(a - b) < 1e-5f; };
    REQUIRE(close(tensor_test::at(causal->view(), {0,0,0}), 1 + norm));
    REQUIRE(close(tensor_test::at(causal->view(), {0,0,1}), 0));
    REQUIRE(close(tensor_test::at(causal->view(), {0,1,0}), norm / 2));
    REQUIRE(close(tensor_test::at(causal->view(), {0,1,1}), 1 + norm / 2));

    options.causal = false;
    auto full = transformer_block(x.view(), weights, options);
    REQUIRE(full);
    REQUIRE(close(tensor_test::at(full->view(), {0,0,1}), norm / 2));
    const float neg_inf = -std::numeric_limits<float>::infinity();
    auto mask = tensor_test::make({2}, {neg_inf, 0});
    options.additive_mask = mask.view();
    auto masked = transformer_block(x.view(), weights, options);
    REQUIRE(masked);
    REQUIRE(close(tensor_test::at(masked->view(), {0,0,0}), 1));
    REQUIRE(close(tensor_test::at(masked->view(), {0,0,1}), norm));
    options.additive_mask.reset();

    TransformerAttentionWeights zero_output{identity.view(), identity.view(), identity.view(), zero.view()};
    auto residual = transformer_block(x.view(), zero_output, options);
    REQUIRE(residual);
    REQUIRE(tensor_test::at(residual->view(), {0,0,0}) == 1);
    REQUIRE(tensor_test::at(residual->view(), {0,1,1}) == 1);
    options.feed_forward = TransformerFeedForward{identity.view(), zero.view(), ActivationOp::silu};
    auto zero_ff = transformer_block(x.view(), zero_output, options);
    REQUIRE(zero_ff);
    REQUIRE(tensor_test::at(zero_ff->view(), {0,0,0}) == 1);
    options.feed_forward = TransformerFeedForward{identity.view(), identity.view(), ActivationOp::silu};
    auto ff = transformer_block(x.view(), zero_output, options);
    REQUIRE(ff);
    const float silu = norm / (1 + std::exp(-norm));
    REQUIRE(close(tensor_test::at(ff->view(), {0,0,0}), 1 + silu));
    REQUIRE(close(tensor_test::at(ff->view(), {0,0,1}), 0));
    options.feed_forward.reset();

    auto grouped_x = tensor_test::make({1,1,4}, {1,2,3,4});
    auto q = tensor_test::make({4,4}, {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0});
    auto kv = tensor_test::make({4,2}, {1,0, 0,1, 0,0, 0,0});
    auto out = tensor_test::make({4,4}, {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1});
    TransformerAttentionWeights grouped_weights{q.view(), kv.view(), kv.view(), out.view()};
    TransformerBlockOptions grouped_options;
    grouped_options.query_heads = 2;
    grouped_options.kv_heads = 1;
    grouped_options.depth = 2;
    auto grouped = transformer_block(grouped_x.view(), grouped_weights, grouped_options);
    REQUIRE(grouped);
    const float grouped_norm = 1.0f / std::sqrt(7.5f + grouped_options.epsilon);
    REQUIRE(close(tensor_test::at(grouped->view(), {0,0,0}), 1 + grouped_norm));
    REQUIRE(close(tensor_test::at(grouped->view(), {0,0,1}), 2 + 2 * grouped_norm));
    REQUIRE(close(tensor_test::at(grouped->view(), {0,0,2}), 3 + grouped_norm));
    REQUIRE(close(tensor_test::at(grouped->view(), {0,0,3}), 4 + 2 * grouped_norm));

    grouped_options.query_heads = 3;
    grouped_options.kv_heads = 2;
    auto bad_heads = transformer_block(grouped_x.view(), grouped_weights, grouped_options);
    REQUIRE(!bad_heads);
    REQUIRE(bad_heads.error().code == ErrorCode::invalid_shape);
    auto bad_weight = transformer_block(x.view(), TransformerAttentionWeights{zero.view(), zero.view(), zero.view(), kv.view()}, options);
    REQUIRE(!bad_weight);
    REQUIRE(bad_weight.error().code == ErrorCode::incompatible_shape);
    auto bad_mask = tensor_test::make({3}, {0,0,0});
    options.additive_mask = bad_mask.view();
    REQUIRE(!transformer_block(x.view(), weights, options));
    options.additive_mask.reset();
    options.max_workspace_bytes = 0;
    auto budget = transformer_block(x.view(), weights, options);
    REQUIRE(!budget);
    REQUIRE(budget.error().code == ErrorCode::allocation);
    options.max_workspace_bytes = default_max_bytes;
    options.max_output_bytes = 1;
    auto output_budget = transformer_block(x.view(), weights, options);
    REQUIRE(!output_budget);
    REQUIRE(output_budget.error().code == ErrorCode::allocation);
    options.max_output_bytes = default_max_bytes;
    std::stop_source stop;
    stop.request_stop();
    options.stop_token = stop.get_token();
    auto cancelled = transformer_block(x.view(), weights, options);
    REQUIRE(!cancelled);
    REQUIRE(cancelled.error().code == ErrorCode::cancelled);
}
