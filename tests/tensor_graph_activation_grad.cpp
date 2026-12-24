// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/autograd.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace cx::tensor;
namespace {
void require(bool condition) {
    if (!condition) throw std::runtime_error("Graph activation gradient test failed");
}
template<class T> T take(Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}
Tensor make_tensor(const Shape& shape, const std::vector<float>& data) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    require(take(elements(shape)) == data.size());
    for (std::size_t i = 0; i < data.size(); ++i)
        require(write_f32(tensor.view(), index_from_linear(shape, i), data[i]).has_value());
    return tensor;
}
float at(const Tensor& tensor, std::size_t i) {
    return take(read_f32(tensor.view(), index_from_linear(tensor.shape(), i)));
}
void close(float actual, double expected, double tolerance = 3e-4) {
    require(std::abs(static_cast<double>(actual) - expected) <= tolerance * (1 + std::abs(expected)));
}
NodeId unary_node(Graph& graph, GraphOp op, NodeId input, GraphParameters parameters = {}) {
    const std::array<NodeId, 1> args{input};
    return take(graph.operation(op, args, parameters));
}
NodeId binary_node(Graph& graph, GraphOp op, NodeId a, NodeId b) {
    const std::array<NodeId, 2> args{a, b};
    return take(graph.operation(op, args));
}
double evaluate(const Graph& graph, std::span<const InputBinding> bindings, NodeId loss) {
    const std::array<NodeId, 1> outputs{loss};
    auto values = take(graph.execute(bindings, outputs));
    return at(values[0], 0);
}
void finite_difference(GraphOp op, const Shape& shape, GraphParameters parameters,
                       const std::vector<float>& data, const std::vector<float>& weights) {
    Graph graph;
    auto input = take(graph.input(DType::f32, shape));
    auto activated = unary_node(graph, op, input, parameters);
    auto weight = take(graph.constant(make_tensor(shape, weights)));
    auto product = binary_node(graph, GraphOp::mul, activated, weight);
    // Two paths exercise gradient accumulation through the same activation.
    auto doubled = binary_node(graph, GraphOp::add, product, product);
    auto loss = unary_node(graph, GraphOp::sum, doubled);
    auto tensor = make_tensor(shape, data);
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    const std::array<NodeId, 1> wrt{input};
    auto gradients = take(differentiate(graph, bindings, loss, wrt));
    const float step = 0.002f;
    for (std::size_t i = 0; i < data.size(); ++i) {
        auto plus = data, minus = data;
        plus[i] += step;
        minus[i] -= step;
        auto p = make_tensor(shape, plus), m = make_tensor(shape, minus);
        const std::array<InputBinding, 1> pb{{{input, p.view()}}}, mb{{{input, m.view()}}};
        double numeric = (evaluate(graph, pb, loss) - evaluate(graph, mb, loss)) / (2 * step);
        close(at(gradients[0], i), numeric, 0.001);
    }
}
void special_activation(GraphOp op, const std::vector<double>& expected) {
    Graph graph;
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto input = take(graph.input(DType::f32, {6}));
    auto output = unary_node(graph, op, input);
    auto loss = unary_node(graph, GraphOp::sum, output);
    auto tensor = make_tensor({6}, {-inf, -100, 0, 100, inf, nan});
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    const std::array<NodeId, 1> wrt{input};
    auto gradients = take(differentiate(graph, bindings, loss, wrt));
    for (std::size_t i = 0; i < expected.size(); ++i) close(at(gradients[0], i), expected[i], 1e-6);
    require(std::isnan(at(gradients[0], 5)));
}
void softmax_constant_upstream() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {2, 3, 2}));
    GraphParameters parameters;
    parameters.axis = 1;
    auto output = unary_node(graph, GraphOp::softmax, input, parameters);
    auto loss = unary_node(graph, GraphOp::sum, output);
    auto tensor = make_tensor({2, 3, 2}, {1, 2, 3, 4, 5, 6, -3, 0, -1, 2, 1, 4});
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    const std::array<NodeId, 1> wrt{input};
    auto gradients = take(differentiate(graph, bindings, loss, wrt));
    for (std::size_t i = 0; i < 12; ++i) close(at(gradients[0], i), 0, 1e-7);
}
void cancellation() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {2}));
    auto output = unary_node(graph, GraphOp::sigmoid, input);
    auto loss = unary_node(graph, GraphOp::sum, output);
    auto tensor = make_tensor({2}, {0, 1});
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    const std::array<NodeId, 1> wrt{input};
    std::stop_source source;
    source.request_stop();
    auto result = differentiate(graph, bindings, loss, wrt, source.get_token());
    require(!result && result.error().code == ErrorCode::cancelled);
}
}
int main() {
    const std::vector<float> data{-2, -0.5f, 0, 0.7f, 1.5f, 3};
    const std::vector<float> weights{1, -2, 0.5f, 3, -1, 2};
    for (auto op : {GraphOp::sigmoid, GraphOp::tanh, GraphOp::silu, GraphOp::gelu})
        finite_difference(op, {2, 3}, {}, data, weights);
    GraphParameters parameters;
    parameters.axis = 0;
    finite_difference(GraphOp::softmax, {2, 3}, parameters, data, weights);
    parameters.axis = 1;
    finite_difference(GraphOp::softmax, {2, 3}, parameters, data, weights);
    special_activation(GraphOp::relu, {0, 0, 0, 1, 1});
    special_activation(GraphOp::sigmoid, {0, 0, 0.25, 0, 0});
    special_activation(GraphOp::tanh, {0, 0, 1, 0, 0});
    special_activation(GraphOp::silu, {0, 0, 0.5, 1, 1});
    special_activation(GraphOp::gelu, {0, 0, 0.5, 1, 1});
    softmax_constant_upstream();
    cancellation();
    finite_difference(GraphOp::layer_norm, {2, 3}, parameters, data, weights);
    finite_difference(GraphOp::rms_norm, {2, 3}, parameters, data, weights);
}
