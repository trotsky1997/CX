// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/tensor_gated_feed_forward.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <stop_token>

using namespace cx::tensor;

namespace {

Tensor make_matrix(Shape shape, std::initializer_list<float> values) {
    auto result = Tensor::allocate(DType::f32, shape);
    assert(result);
    auto tensor = std::move(result.value());
    std::size_t flat = 0;
    for (float value : values) {
        Shape index(shape.size(), 0);
        auto n = flat++;
        for (std::size_t i = shape.size(); i-- > 0;) {
            index[i] = n % shape[i];
            n /= shape[i];
        }
        auto written = write_f32(tensor.view(), index, value);
        assert(written);
    }
    return tensor;
}

void check_value(TensorView tensor, const Shape& index, float expected) {
    auto actual = read_f32(tensor, index);
    assert(actual);
    assert(std::fabs(actual.value() - expected) < 2e-5f);
}

float reference_activation(float x, GatedFeedForwardOp op) {
    if (op == GatedFeedForwardOp::swiglu)
        return x / (1.0f + std::exp(-x));
    return 0.5f * x * (1.0f + std::erf(x / std::sqrt(2.0f)));
}

} // namespace

int main() {
    // Two batches, two tokens each, hidden 2, intermediate 3.
    auto input = make_matrix({2, 2, 2}, {1, 2, -1, 3, 0, 1, 2, -2});
    auto gate = make_matrix({2, 3}, {1, 0, -1, 0, 1, 1});
    auto up = make_matrix({2, 3}, {2, 1, 0, 1, -1, 2});
    auto down = make_matrix({3, 2}, {1, 0, 0, 1, 1, -1});
    GatedFeedForwardWeights weights{gate.view(), up.view(), down.view()};

    const float rows[4][2] = {{1, 2}, {-1, 3}, {0, 1}, {2, -2}};
    for (auto op : {GatedFeedForwardOp::swiglu, GatedFeedForwardOp::geglu}) {
        GatedFeedForwardOptions options;
        options.operation = op;
        options.max_workspace_bytes = 4 * 4 * 3 * sizeof(float);
        options.max_output_bytes = 4 * 2 * sizeof(float);
        auto result = gated_feed_forward(input.view(), weights, options);
        assert(result);
        assert(result.value().shape() == Shape({2, 2, 2}));
        for (std::size_t r = 0; r < 4; ++r) {
            const float a = rows[r][0], b = rows[r][1];
            const float p0 = reference_activation(a, op) * (2 * a + b);
            const float p1 = reference_activation(b, op) * (a - b);
            const float p2 = reference_activation(-a + b, op) * (2 * b);
            check_value(result.value().view(), {r / 2, r % 2, 0}, p0 + p2);
            check_value(result.value().view(), {r / 2, r % 2, 1}, p1 - p2);
        }
        --options.max_workspace_bytes;
        assert(!gated_feed_forward(input.view(), weights, options));
        ++options.max_workspace_bytes;
        --options.max_output_bytes;
        assert(!gated_feed_forward(input.view(), weights, options));
    }

    auto wrong = make_matrix({2, 2}, {1, 0, 0, 1});
    GatedFeedForwardWeights invalid{gate.view(), wrong.view(), down.view()};
    assert(!gated_feed_forward(input.view(), invalid));
    std::stop_source stop;
    stop.request_stop();
    GatedFeedForwardOptions cancelled;
    cancelled.stop_token = stop.get_token();
    auto stopped = gated_feed_forward(input.view(), weights, cancelled);
    assert(!stopped);
    assert(stopped.error().code == ErrorCode::cancelled);
}
