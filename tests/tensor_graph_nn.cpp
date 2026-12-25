// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/graph.hpp"
#include <cx/tensor/activation.hpp>
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace cx::tensor;
namespace {
void require(bool condition) {
    if (!condition) throw std::runtime_error("Graph NN test failed");
}
template<class T> T take(Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}
void close(float actual, double expected) {
    require(std::abs(static_cast<double>(actual) - expected) < 2e-6);
}
Tensor make_tensor(const Shape& shape, const std::vector<float>& data) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    require(take(elements(shape)) == data.size());
    for (std::size_t i = 0; i < data.size(); ++i) {
        auto status = write_f32(tensor.view(), index_from_linear(shape, i), data[i]);
        require(status.has_value());
    }
    return tensor;
}
float at(const Tensor& tensor, std::size_t i) {
    return take(read_f32(tensor.view(), index_from_linear(tensor.shape(), i)));
}
void activations() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {5}));
    const std::array<NodeId, 1> args{input};
    const std::array<GraphOp, 4> ops{GraphOp::sigmoid, GraphOp::tanh, GraphOp::silu, GraphOp::gelu};
    std::vector<NodeId> outputs;
    for (auto op : ops) outputs.push_back(take(graph.operation(op, args)));
    const std::vector<float> data{-4, -1, 0, 1, 4};
    auto tensor = make_tensor({5}, data);
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    auto values = take(graph.execute(bindings, outputs));
    for (std::size_t i = 0; i < data.size(); ++i) {
        const double x = data[i], s = 1 / (1 + std::exp(-x));
        close(at(values[0], i), s);
        close(at(values[1], i), std::tanh(x));
        close(at(values[2], i), x * s);
        close(at(values[3], i), 0.5 * x * (1 + std::erf(x / std::sqrt(2.0))));
    }
}
void normalization() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {2, 3, 2}));
    const std::array<NodeId, 1> args{input};
    GraphParameters parameters;
    parameters.axis = 1;
    parameters.epsilon = 0.25f;
    const std::array<NodeId, 3> outputs{
        take(graph.operation(GraphOp::softmax, args, parameters)),
        take(graph.operation(GraphOp::layer_norm, args, parameters)),
        take(graph.operation(GraphOp::rms_norm, args, parameters))};
    const std::vector<float> data{1, 2, 3, 4, 5, 6, -3, 0, -1, 2, 1, 4};
    auto tensor = make_tensor({2, 3, 2}, data);
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    auto values = take(graph.execute(bindings, outputs));
    for (std::size_t batch = 0; batch < 2; ++batch) {
        for (std::size_t col = 0; col < 2; ++col) {
            double mean = 0, square = 0, variance = 0, exp_sum = 0;
            const auto offset = batch * 6 + col;
            for (std::size_t k = 0; k < 3; ++k) {
                double x = data[offset + 2*k];
                mean += x / 3;
                square += x*x / 3;
                exp_sum += std::exp(x);
            }
            for (std::size_t k = 0; k < 3; ++k) {
                double d = data[offset + 2*k] - mean;
                variance += d*d / 3;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                const auto index = offset + 2*k;
                double x = data[index];
                close(at(values[0], index), std::exp(x) / exp_sum);
                close(at(values[1], index), (x - mean) / std::sqrt(variance + parameters.epsilon));
                close(at(values[2], index), x / std::sqrt(square + parameters.epsilon));
            }
        }
    }
}
void softmax_special_values() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {3, 3}));
    const std::array<NodeId, 1> args{input};
    GraphParameters parameters;
    parameters.axis = 1;
    const std::array<NodeId, 1> outputs{take(graph.operation(GraphOp::softmax, args, parameters))};
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto tensor = make_tensor({3, 3}, {inf, 0, inf, -inf, -inf, -inf, 1, nan, 2});
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    auto values = take(graph.execute(bindings, outputs));
    close(at(values[0], 0), 0.5);
    close(at(values[0], 1), 0);
    close(at(values[0], 2), 0.5);
    for (std::size_t i = 3; i < 6; ++i) close(at(values[0], i), 1.0 / 3);
    for (std::size_t i = 6; i < 9; ++i) require(std::isnan(at(values[0], i)));
}
void gelu_tail_instrumentation() {
    Graph graph;
    const auto input=take(graph.input(DType::f32,{2}));
    const auto activated=take(graph.operation(GraphOp::gelu,std::array{input}));
    auto value=make_tensor({2},{-10,10});
    const std::array bindings{InputBinding{input,value.view()}};
    auto eager=take(activate(value.view(),ActivationOp::gelu));
    auto actual=take(graph.execute(bindings,std::array{activated}));
    // These independent analytic references are for exact GELU, not tanh approximation.
    constexpr double expected=-7.61985302416047e-23;
    require(at(eager,0)<0 && std::abs(at(eager,0)/expected-1)<2e-6);
    require(at(actual[0],0)==at(eager,0));
    require(at(actual[0],1)==10);
    auto upstream=make_tensor({2},{2,3});
    auto gradient=take(differentiate_seeded(graph,bindings,activated,upstream.view(),std::array{input}));
    constexpr double derivative=-7.61840009646418e-22;
    require(at(gradient[0],0)<0 && std::abs(at(gradient[0],0)/(2*derivative)-1)<2e-6);
    require(at(gradient[0],1)==3);
    require(write_f32(value.view(),Shape{0},0).has_value());
    require(at(actual[0],0)==at(eager,0));
}

}
int main() {
    activations();
    normalization();
    softmax_special_values();
    gelu_tail_instrumentation();
}
