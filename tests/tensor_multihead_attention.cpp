// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/multihead_attention.hpp>
#include <limits>
#include <stop_token>
using namespace cx::tensor;

int main() {
    auto q = tensor_test::make({1,4,2,1}, {0,0,0,0,0,0,0,0});
    auto k = tensor_test::make({1,2,2,1}, {0,0,0,0});
    auto v = tensor_test::make({1,2,2,2}, {2,4,6,8,10,12,14,16});
    auto grouped = multihead_attention(q.view(), k.view(), v.view());
    REQUIRE(grouped);
    REQUIRE(grouped->shape() == Shape({1,4,2,2}));
    for (std::size_t h = 0; h < 4; ++h)
        for (std::size_t r = 0; r < 2; ++r) {
            REQUIRE(tensor_test::at(grouped->view(), {0,h,r,0}) == (h < 2 ? 4 : 12));
            REQUIRE(tensor_test::at(grouped->view(), {0,h,r,1}) == (h < 2 ? 6 : 14));
        }
    MultiheadAttentionOptions causal;
    causal.causal = true;
    auto prefix = multihead_attention(q.view(), k.view(), v.view(), causal);
    REQUIRE(prefix);
    REQUIRE(tensor_test::at(prefix->view(), {0,2,0,0}) == 10);
    REQUIRE(tensor_test::at(prefix->view(), {0,2,1,0}) == 12);
    causal.causal_offset = 1;
    auto cached = multihead_attention(q.view(), k.view(), v.view(), causal);
    REQUIRE(cached);
    REQUIRE(tensor_test::at(cached->view(), {0,0,0,0}) == 4);

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto mask = tensor_test::make({2}, {-inf,0});
    auto special = tensor_test::make({1,2,2,1}, {nan,6,nan,14});
    MultiheadAttentionOptions masked;
    masked.additive_mask = mask.view();
    auto selected = multihead_attention(q.view(), k.view(), special.view(), masked);
    REQUIRE(selected);
    REQUIRE(tensor_test::at(selected->view(), {0,0,0,0}) == 6);
    REQUIRE(tensor_test::at(selected->view(), {0,3,1,0}) == 14);
    auto hidden = tensor_test::make({1,1,1,2}, {-inf,-inf});
    masked.additive_mask = hidden.view();
    auto zeros = multihead_attention(q.view(), k.view(), special.view(), masked);
    REQUIRE(zeros);
    REQUIRE(tensor_test::at(zeros->view(), {0,0,0,0}) == 0);

    auto one = tensor_test::make({1,1,1,1}, {1});
    auto large = tensor_test::make({1,1,2,1}, {1000,1000});
    auto vals = tensor_test::make({1,1,2,1}, {2,6});
    auto stable = multihead_attention(one.view(), large.view(), vals.view());
    REQUIRE(stable);
    REQUIRE(tensor_test::at(stable->view(), {0,0,0,0}) == 4);
    auto infinite = tensor_test::make({1,1,2,1}, {inf,inf});
    auto shared = multihead_attention(one.view(), infinite.view(), vals.view());
    REQUIRE(shared);
    REQUIRE(tensor_test::at(shared->view(), {0,0,0,0}) == 4);

    auto empty_k = Tensor::allocate(DType::f32, {1,1,0,1});
    auto empty_v = Tensor::allocate(DType::f32, {1,1,0,2});
    REQUIRE(empty_k); REQUIRE(empty_v);
    auto empty = multihead_attention(one.view(), empty_k->view(), empty_v->view());
    REQUIRE(empty);
    REQUIRE(tensor_test::at(empty->view(), {0,0,0,1}) == 0);
    auto bad_heads = tensor_test::make({1,3,1,1}, {0,0,0});
    REQUIRE(!multihead_attention(bad_heads.view(), k.view(), v.view()));
    auto bad_mask = tensor_test::make({3}, {0,0,0});
    masked.additive_mask = bad_mask.view();
    REQUIRE(!multihead_attention(q.view(), k.view(), v.view(), masked));
    MultiheadAttentionOptions budget;
    budget.max_bytes = 4;
    REQUIRE(!multihead_attention(one.view(), large.view(), vals.view(), budget));
    std::stop_source stop;
    stop.request_stop();
    MultiheadAttentionOptions cancelled;
    cancelled.stop_token = stop.get_token();
    auto interrupted = multihead_attention(one.view(), large.view(), vals.view(), cancelled);
    REQUIRE(!interrupted);
    REQUIRE(interrupted.error().code == ErrorCode::cancelled);

    // Borrow a transposed sequence/depth view using the layout's stride interface.
    auto backing = tensor_test::make({1,1,2,2}, {1,3,2,4});
    auto transposed = static_cast<const Tensor&>(backing).view();
    std::swap(transposed.layout.strides[2], transposed.layout.strides[3]);
    auto tq = tensor_test::make({1,1,1,2}, {0,0});
    auto strided = multihead_attention(tq.view(), transposed, transposed);
    REQUIRE(strided);
    REQUIRE(tensor_test::at(strided->view(), {0,0,0,0}) == 2);
    REQUIRE(tensor_test::at(strided->view(), {0,0,0,1}) == 3);
}
