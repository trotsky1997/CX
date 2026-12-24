#include <cx/tensor/grouped_attention.hpp>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace cx::tensor;

namespace {
void check(bool condition) {
    if (!condition) {
        std::cerr << "Grouped attention test failed\n";
        std::abort();
    }
}

Tensor make_tensor(Shape shape, const std::vector<float>& data) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    check(tensor.has_value());
    Shape index(shape.size(), 0);
    for (std::size_t n = 0; n < data.size(); ++n) {
        check(write_f32(tensor->view(), index, data[n]).has_value());
        for (std::size_t d = shape.size(); d > 0; --d) {
            if (++index[d - 1] < shape[d - 1]) break;
            index[d - 1] = 0;
        }
    }
    return std::move(*tensor);
}

float at(const Tensor& tensor, std::size_t h, std::size_t i, std::size_t d = 0) {
    const std::array<std::size_t, 4> index{0, h, i, d};
    auto x = read_f32(tensor.view(), index);
    check(x.has_value());
    return *x;
}
void near(float actual, float expected) {
    check(std::abs(actual - expected) < 1e-5f);
}
}

int main() {
    // Two query heads per KV head. Equal logits yield the mean of V.
    auto q = make_tensor({1, 4, 2, 1}, {0, 0, 0, 0, 0, 0, 0, 0});
    auto k = make_tensor({1, 2, 2, 1}, {1, 2, 3, 4});
    auto v = make_tensor({1, 2, 2, 1}, {2, 6, 10, 14});
    auto result = grouped_attention(q.view(), k.view(), v.view());
    check(result.has_value());
    check(result->shape() == Shape({1, 4, 2, 1}));
    for (std::size_t h = 0; h < 4; ++h)
        for (std::size_t i = 0; i < 2; ++i)
            near(at(*result, h, i), h < 2 ? 4.0f : 12.0f);

    GroupedAttentionOptions causal;
    causal.causal = true;
    auto masked = grouped_attention(q.view(), k.view(), v.view(), causal);
    check(masked.has_value());
    near(at(*masked, 0, 0), 2);
    near(at(*masked, 2, 0), 10);
    near(at(*masked, 3, 1), 12);
    causal.causal_offset = 1;
    auto offset = grouped_attention(q.view(), k.view(), v.view(), causal);
    check(offset.has_value());
    near(at(*offset, 0, 0), 4);

    const float neg_inf = -std::numeric_limits<float>::infinity();
    auto mask = make_tensor({2, 2}, {neg_inf, 0, neg_inf, neg_inf});
    GroupedAttentionOptions options;
    options.additive_mask = mask.view();
    auto excluded = grouped_attention(q.view(), k.view(), v.view(), options);
    check(excluded.has_value());
    near(at(*excluded, 0, 0), 6);
    near(at(*excluded, 2, 0), 14);
    near(at(*excluded, 0, 1), 0);

    // Large logits exercise subtraction of the maximum before exponentiation.
    auto large_q = make_tensor({1, 1, 1, 1}, {1000});
    auto large_k = make_tensor({1, 1, 2, 1}, {1, 2});
    auto large_v = make_tensor({1, 1, 2, 2}, {1, 3, 7, 9});
    auto stable = grouped_attention(large_q.view(), large_k.view(), large_v.view());
    check(stable.has_value());
    near(at(*stable, 0, 0, 0), 7);
    near(at(*stable, 0, 0, 1), 9);

    auto bad_heads = make_tensor({1, 3, 1, 1}, {1, 2, 3});
    check(!grouped_attention(bad_heads.view(), k.view(), v.view()));
    auto bad_mask = make_tensor({3}, {0, 0, 0});
    options.additive_mask = bad_mask.view();
    check(!grouped_attention(q.view(), k.view(), v.view(), options));
    options = {};
    options.max_bytes = 1;
    check(!grouped_attention(q.view(), k.view(), v.view(), options));
}
