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
void exponential_contract() {
    Graph graph;
    const auto x = take(graph.input(DType::f32, {4}));
    const auto integer = take(graph.input(DType::i32, {4}));
    const auto before = graph.nodes().size();
    auto bad_type = graph.operation(GraphOp::exp, std::array{integer});
    require(!bad_type && bad_type.error().code == ErrorCode::dtype);
    auto bad_arity = graph.operation(GraphOp::exp, std::array{x,x});
    require(!bad_arity && bad_arity.error().code == ErrorCode::graph);
    require(graph.nodes().size() == before);
    const auto exponent = unary_node(graph, GraphOp::exp, x);
    require(graph.nodes()[exponent].shape == Shape({4}));
    const auto loss = unary_node(graph, GraphOp::sum, exponent);
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto input = make_tensor({4}, {-inf, 0, inf, nan});
    const std::array bindings{InputBinding{x,input.view()}};
    auto forward = take(graph.execute(bindings, std::array{exponent}));
    auto grad = take(differentiate(graph, bindings, loss, std::array{x}));
    for (const auto* t : {&forward[0], &grad[0]}) {
        require(at(*t, 0) == 0);
        require(at(*t, 1) == 1);
        require(std::isinf(at(*t, 2)) && at(*t, 2) > 0);
        require(std::isnan(at(*t, 3)));
    }

    Graph empty;
    const auto e = take(empty.input(DType::f32, {0}));
    const auto e_exp = unary_node(empty, GraphOp::exp, e);
    const auto e_loss = unary_node(empty, GraphOp::sum, e_exp);
    auto zero = make_tensor({0}, {});
    const std::array empty_bindings{InputBinding{e,zero.view()}};
    auto e_values = take(empty.execute(empty_bindings, std::array{e_exp,e_loss}));
    require(e_values[0].shape() == Shape({0}) && at(e_values[1], 0) == 0);
    auto e_grad = take(differentiate(empty, empty_bindings, e_loss, std::array{e}));
    require(e_grad[0].shape() == Shape({0}));
}

void sqrt_contract() {
    Graph graph;
    const auto x = take(graph.input(DType::f32, {3}));
    const auto before = graph.nodes().size();
    auto invalid = graph.operation(GraphOp::sqrt, std::array{x,x});
    require(!invalid && invalid.error().code == ErrorCode::graph);
    require(graph.nodes().size() == before);
    const auto y = unary_node(graph, GraphOp::sqrt, x);
    require(graph.nodes()[y].shape == Shape({3}));
    auto input = make_tensor({3}, {1,4,9});
    auto seed = make_tensor({3}, {2,-4,6});
    const std::array bindings{InputBinding{x,input.view()}};
    auto fwd = take(graph.execute(bindings, std::array{y}));
    for (std::size_t i = 0; i < 3; ++i) close(at(fwd[0], i), i + 1);
    auto gradient = take(differentiate_seeded(graph, bindings, y, seed.view(), std::array{x}));
    close(at(gradient[0], 0), 1);
    close(at(gradient[0], 1), -1);
    close(at(gradient[0], 2), 1);

    Graph special;
    const auto a = take(special.input(DType::f32, {4}));
    const auto b = unary_node(special, GraphOp::sqrt, a);
    const auto loss = unary_node(special, GraphOp::sum, b);
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto values = make_tensor({4}, {-1, 0, inf, nan});
    const std::array special_bindings{InputBinding{a,values.view()}};
    auto forward = take(special.execute(special_bindings, std::array{b}));
    auto grad = take(differentiate(special, special_bindings, loss, std::array{a}));
    require(std::isnan(at(forward[0],0)) && std::isnan(at(grad[0],0)));
    require(at(forward[0],1) == 0 && std::isinf(at(grad[0],1)) && at(grad[0],1) > 0);
    require(std::isinf(at(forward[0],2)) && at(grad[0],2) == 0);
    require(std::isnan(at(forward[0],3)) && std::isnan(at(grad[0],3)));
}

void logarithm_contract() {
    Graph graph;
    const auto x = take(graph.input(DType::f32, {3}));
    const auto integer = take(graph.input(DType::i32, {3}));
    const auto before = graph.nodes().size();
    auto invalid = graph.operation(GraphOp::log, std::array{integer});
    require(!invalid && invalid.error().code == ErrorCode::dtype);
    require(graph.nodes().size() == before);
    const auto y = unary_node(graph, GraphOp::log, x);
    require(graph.nodes()[y].shape == Shape({3}));
    auto input = make_tensor({3}, {1,2,4});
    auto seed = make_tensor({3}, {2,-4,8});
    const std::array bindings{InputBinding{x,input.view()}};
    auto forward = take(graph.execute(bindings, std::array{y}));
    close(at(forward[0], 0), 0);
    close(at(forward[0], 1), std::log(2.0));
    close(at(forward[0], 2), std::log(4.0));
    auto grad = take(differentiate_seeded(graph, bindings, y, seed.view(), std::array{x}));
    close(at(grad[0],0), 2);
    close(at(grad[0],1), -2);
    close(at(grad[0],2), 2);

    Graph special;
    const auto a = take(special.input(DType::f32, {4}));
    const auto b = unary_node(special, GraphOp::log, a);
    const auto loss = unary_node(special, GraphOp::sum, b);
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto values = make_tensor({4}, {-1, 0, inf, nan});
    const std::array special_bindings{InputBinding{a,values.view()}};
    auto special_forward = take(special.execute(special_bindings, std::array{b}));
    auto special_grad = take(differentiate(special, special_bindings, loss, std::array{a}));
    require(std::isnan(at(special_forward[0],0)) && std::isnan(at(special_grad[0],0)));
    require(std::isinf(at(special_forward[0],1)) && at(special_forward[0],1) < 0);
    require(std::isinf(at(special_grad[0],1)) && at(special_grad[0],1) > 0);
    require(std::isinf(at(special_forward[0],2)) && at(special_grad[0],2) == 0);
    require(std::isnan(at(special_forward[0],3)) && std::isnan(at(special_grad[0],3)));
}

void negation_contract() {
    Graph graph;
    const auto input = take(graph.input(DType::f32, {5}));
    const auto out = unary_node(graph, GraphOp::neg, input);
    const auto twice = unary_node(graph, GraphOp::neg, out);
    require(graph.nodes()[out].shape == Shape({5}));
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto data = make_tensor({5}, {0,-0.0f,inf,-inf,nan});
    auto seed = make_tensor({5}, {1,-2,3,-4,nan});
    const std::array bindings{InputBinding{input,data.view()}};
    auto value = take(graph.execute(bindings, std::array{out,twice}));
    require(at(value[0],0) == 0 && std::signbit(at(value[0],0)));
    require(at(value[0],1) == 0 && !std::signbit(at(value[0],1)));
    require(at(value[0],2) == -inf && at(value[0],3) == inf && std::isnan(at(value[0],4)));
    require(!std::signbit(at(value[1],0)) && std::signbit(at(value[1],1)));
    auto grad = take(differentiate_seeded(graph, bindings, out, seed.view(), std::array{input}));
    auto twice_grad = take(differentiate_seeded(graph, bindings, twice, seed.view(), std::array{input}));
    for (std::size_t i = 0; i < 4; ++i) {
        require(at(grad[0],i) == -at(seed,i));
        require(at(twice_grad[0],i) == at(seed,i));
    }
    require(std::isnan(at(grad[0],4)) && std::isnan(at(twice_grad[0],4)));
    const auto before = graph.nodes().size();
    auto invalid = graph.operation(GraphOp::neg, std::array{input,input});
    require(!invalid && invalid.error().code == ErrorCode::graph && graph.nodes().size() == before);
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
    finite_difference(GraphOp::exp, {2, 3}, {}, data, weights);
    exponential_contract();
    finite_difference(GraphOp::sqrt, {2, 3}, {}, {0.5f,1,1.5f,2,3,4}, weights);
    sqrt_contract();
    finite_difference(GraphOp::log, {2, 3}, {}, {0.5f,1,1.5f,2,3,4}, weights);
    logarithm_contract();
    finite_difference(GraphOp::neg, {2,3}, {}, data, weights);
    negation_contract();
    softmax_constant_upstream();
    cancellation();
    finite_difference(GraphOp::layer_norm, {2, 3}, parameters, data, weights);
    finite_difference(GraphOp::rms_norm, {2, 3}, parameters, data, weights);
}
