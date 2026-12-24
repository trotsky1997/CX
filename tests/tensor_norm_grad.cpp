// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stop_token>
#include <utility>
#include <vector>

using namespace cx::tensor;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::abort();
    }
}

template<class T>
T take(Result<T> result) {
    require(result.has_value(), "Unexpected tensor or graph error");
    return std::move(*result);
}

void take_status(Result<void> result) {
    require(result.has_value(), "Unexpected tensor write error");
}

Tensor make_tensor(const Shape& shape, const std::vector<float>& data) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    require(take(elements(shape)) == data.size(), "Test data shape mismatch");
    for (std::size_t i = 0; i < data.size(); ++i)
        take_status(write_f32(tensor.view(), index_from_linear(shape, i), data[i]));
    return tensor;
}

NodeId unary_node(Graph& graph, GraphOp op, NodeId input, GraphParameters parameters = {}) {
    const std::array<NodeId, 1> args{input};
    return take(graph.operation(op, args, parameters));
}

NodeId binary_node(Graph& graph, GraphOp op, NodeId a, NodeId b) {
    const std::array<NodeId, 2> args{a, b};
    return take(graph.operation(op, args));
}

NodeId weighted_loss(Graph& graph, NodeId output, NodeId weights) {
    return unary_node(graph, GraphOp::sum, binary_node(graph, GraphOp::mul, output, weights));
}

void expect_close(float actual, double expected, double tolerance = 3e-5) {
    if (!std::isfinite(actual) || !std::isfinite(expected) ||
        std::abs(static_cast<double>(actual) - expected) > tolerance * (1 + std::abs(expected))) {
        std::fprintf(stderr, "Gradient mismatch: got %.9g, expected %.12g\n", actual, expected);
        std::abort();
    }
}

// Independent double-precision reference for arbitrary contiguous logical shapes.
std::vector<double> reference(const Shape& shape, const std::vector<float>& x,
                              const std::vector<float>& g, std::size_t axis,
                              float epsilon, bool centered) {
    std::size_t inner = 1, outer = 1;
    for (std::size_t d = axis + 1; d < shape.size(); ++d) inner *= shape[d];
    for (std::size_t d = 0; d < axis; ++d) outer *= shape[d];
    const auto width = shape[axis];
    std::vector<double> dx(x.size());
    if (!width) return dx;
    for (std::size_t row = 0; row < outer; ++row) {
        for (std::size_t col = 0; col < inner; ++col) {
            double mean = 0;
            if (centered) {
                for (std::size_t k = 0; k < width; ++k)
                    mean += x[(row * width + k) * inner + col];
                mean /= static_cast<double>(width);
            }
            double variance = 0;
            for (std::size_t k = 0; k < width; ++k) {
                const double v = x[(row * width + k) * inner + col] - mean;
                variance += v * v;
            }
            const double inv = 1 / std::sqrt(variance / static_cast<double>(width) + epsilon);
            double mean_g = 0, mean_gy = 0;
            for (std::size_t k = 0; k < width; ++k) {
                const auto i = (row * width + k) * inner + col;
                mean_g += g[i];
                mean_gy += static_cast<double>(g[i]) * (x[i] - mean) * inv;
            }
            mean_g /= static_cast<double>(width);
            mean_gy /= static_cast<double>(width);
            for (std::size_t k = 0; k < width; ++k) {
                const auto i = (row * width + k) * inner + col;
                const double y = (x[i] - mean) * inv;
                dx[i] = inv * (g[i] - (centered ? mean_g : 0) - y * mean_gy);
            }
        }
    }
    return dx;
}

void norm_case(GraphOp op, const Shape& shape, const std::vector<float>& x,
               const std::vector<float>& weights, std::size_t axis, float epsilon) {
    auto input = make_tensor(shape, x);
    auto weight = make_tensor(shape, weights);
    Graph graph;
    auto a = take(graph.input(DType::f32, shape));
    auto w = take(graph.input(DType::f32, shape));
    GraphParameters parameters;
    parameters.axis = axis;
    parameters.epsilon = epsilon;
    auto y = unary_node(graph, op, a, parameters);
    auto loss = weighted_loss(graph, y, w);
    const std::array<InputBinding, 2> bindings{{{a, input.view()}, {w, weight.view()}}};
    const std::array<NodeId, 2> wrt{a, w};
    auto gradients = take(differentiate(graph, bindings, loss, wrt));
    require(gradients.size() == 2, "Expected two gradients");
    const auto expected = reference(shape, x, weights, axis, epsilon, op == GraphOp::layer_norm);
    const std::array<NodeId, 1> outputs{y};
    auto forward = take(graph.execute(bindings, outputs));
    for (std::size_t i = 0; i < x.size(); ++i) {
        auto index = index_from_linear(shape, i);
        expect_close(take(read_f32(gradients[0].view(), index)), expected[i]);
        expect_close(take(read_f32(gradients[1].view(), index)), take(read_f32(forward[0].view(), index)));
    }
}

void accumulation_case(GraphOp op) {
    const Shape shape{2, 3};
    const std::vector<float> x{1, 2, 4, -3, 0.5f, 2};
    const std::vector<float> weights{2, -1, 3, 1, 4, -2};
    auto input = make_tensor(shape, x);
    auto weight = make_tensor(shape, weights);
    Graph graph;
    auto a = take(graph.input(DType::f32, shape));
    auto w = take(graph.input(DType::f32, shape));
    GraphParameters parameters;
    parameters.axis = 1;
    parameters.epsilon = 0.125f;
    auto y = unary_node(graph, op, a, parameters);
    auto combined = binary_node(graph, GraphOp::add, y, a);
    auto loss = weighted_loss(graph, combined, w);
    const std::array<InputBinding, 2> bindings{{{a, input.view()}, {w, weight.view()}}};
    const std::array<NodeId, 1> wrt{a};
    auto gradients = take(differentiate(graph, bindings, loss, wrt));
    const auto expected = reference(shape, x, weights, 1, parameters.epsilon, op == GraphOp::layer_norm);
    for (std::size_t i = 0; i < x.size(); ++i)
        expect_close(take(read_f32(gradients[0].view(), index_from_linear(shape, i))), expected[i] + weights[i]);
}

void cancellation_case(GraphOp op) {
    const Shape shape{2, 3};
    auto input = make_tensor(shape, {1, 2, 3, 4, 5, 6});
    auto weights = make_tensor(shape, {1, -2, 3, 2, 0, -1});
    Graph graph;
    auto a = take(graph.input(DType::f32, shape));
    auto w = take(graph.input(DType::f32, shape));
    GraphParameters parameters;
    parameters.axis = 1;
    auto y = unary_node(graph, op, a, parameters);
    auto loss = weighted_loss(graph, y, w);
    const std::array<InputBinding, 2> bindings{{{a, input.view()}, {w, weights.view()}}};
    const std::array<NodeId, 1> wrt{a};
    std::stop_source source;
    source.request_stop();
    auto result = differentiate(graph, bindings, loss, wrt, source.get_token());
    require(!result.has_value(), "Cancelled differentiation must return an error");
    require(result.error().code == ErrorCode::cancelled, "Expected cancellation error");
}
}

int main() {
    for (auto op : {GraphOp::layer_norm, GraphOp::rms_norm}) {
        norm_case(op, {2, 3}, {1, 2, 4, -3, 0.5f, 2}, {2, -1, 3, 1, 4, -2}, 1, 1e-5f);
        norm_case(op, {2, 3}, {1, 2, 4, -3, 0.5f, 2}, {2, -1, 3, 1, 4, -2}, 0, 0.25f);
        norm_case(op, {2, 2, 3}, {1, 2, 3, 4, 5, 6, -1, 2, -3, 4, -5, 6},
                  {2, -1, 3, 1, 4, -2, 0, 2, 1, -3, 1, 2}, 1, 0.5f);
        norm_case(op, {2, 3}, {3, 3, 3, -2, -2, -2}, {1, 2, -3, 4, -1, 2}, 1, 0.125f);
        norm_case(op, {2, 1}, {2, -3}, {4, -2}, 1, 0.25f);
        norm_case(op, {2, 3}, {100000, 100001, 100002, -100000, -99999, -99998},
                  {1, -2, 4, -1, 3, 2}, 1, 0.01f);
        norm_case(op, {2, 0, 3}, {}, {}, 1, 1e-5f);
        norm_case(op, {0, 3}, {}, {}, 1, 1e-5f);
        accumulation_case(op);
        cancellation_case(op);
    }
}
