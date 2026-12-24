// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/multihead_attention_backward.hpp>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;

namespace {
bool near(float actual, float expected, float tolerance = 1e-5f) {
    return std::abs(actual - expected) <= tolerance;
}
}

int main() {
    // Two-key softmax with equal logits: dQ is 1, dK is [-1, 1],
    // dV is [0.5, 0.5], and the additive mask derivative is [-1, 1].
    auto q = tensor_test::make({1,1,1,1}, {1});
    auto k = tensor_test::make({1,1,2,1}, {0, 0});
    auto v = tensor_test::make({1,1,2,1}, {1, 3});
    auto g = tensor_test::make({1,1,1,1}, {1});
    auto mask = tensor_test::make({2}, {0, 0});
    MultiheadAttentionBackwardOptions opts;
    opts.additive_mask = mask.view();
    opts.compute_mask_gradient = true;
    auto result = multihead_attention_backward(q.view(), k.view(), v.view(), g.view(), opts);
    REQUIRE(result);
    REQUIRE(near(tensor_test::at(result->query.view(), {0,0,0,0}), 1));
    REQUIRE(near(tensor_test::at(result->key.view(), {0,0,0,0}), -1));
    REQUIRE(near(tensor_test::at(result->key.view(), {0,0,1,0}), 1));
    REQUIRE(near(tensor_test::at(result->value.view(), {0,0,0,0}), .5f));
    REQUIRE(near(tensor_test::at(result->value.view(), {0,0,1,0}), .5f));
    REQUIRE(result->additive_mask);
    REQUIRE(near(tensor_test::at(result->additive_mask->view(), {0}), -1));
    REQUIRE(near(tensor_test::at(result->additive_mask->view(), {1}), 1));

    // Two query heads share one KV head; their value-gradient contributions sum.
    auto q2 = tensor_test::make({1,2,1,1}, {0, 0});
    auto k2 = tensor_test::make({1,1,2,1}, {0, 0});
    auto v2 = tensor_test::make({1,1,2,1}, {2, 4});
    auto g2 = tensor_test::make({1,2,1,1}, {1, 2});
    auto grouped = multihead_attention_backward(q2.view(), k2.view(), v2.view(), g2.view());
    REQUIRE(grouped);
    REQUIRE(near(tensor_test::at(grouped->value.view(), {0,0,0,0}), 1.5f));
    REQUIRE(near(tensor_test::at(grouped->value.view(), {0,0,1,0}), 1.5f));

    // Causal exclusions contribute no gradient to future key/value positions.
    auto cq = tensor_test::make({1,1,1,1}, {0});
    auto ck = tensor_test::make({1,1,2,1}, {0, 0});
    auto cv = tensor_test::make({1,1,2,1}, {2, 9});
    auto cg = tensor_test::make({1,1,1,1}, {3});
    MultiheadAttentionBackwardOptions causal;
    causal.causal = true;
    auto prefix = multihead_attention_backward(cq.view(), ck.view(), cv.view(), cg.view(), causal);
    REQUIRE(prefix);
    REQUIRE(tensor_test::at(prefix->value.view(), {0,0,0,0}) == 3);
    REQUIRE(tensor_test::at(prefix->value.view(), {0,0,1,0}) == 0);
    REQUIRE(tensor_test::at(prefix->key.view(), {0,0,1,0}) == 0);

    auto wrong_gradient = tensor_test::make({1,1,1,2}, {1, 1});
    REQUIRE(!multihead_attention_backward(q.view(), k.view(), v.view(), wrong_gradient.view()));
    std::stop_source stop;
    stop.request_stop();
    MultiheadAttentionBackwardOptions cancelled;
    cancelled.stop_token = stop.get_token();
    auto stopped = multihead_attention_backward(q.view(), k.view(), v.view(), g.view(), cancelled);
    REQUIRE(!stopped);
    REQUIRE(stopped.error().code == ErrorCode::cancelled);
}
