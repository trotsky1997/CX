// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>

namespace {
using namespace cx::tensor;
template<class T> T take(Result<T> value) { REQUIRE(value); return std::move(*value); }
void expect(TensorView value, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(value.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i = 0;
    for (float scalar : expected) REQUIRE(tensor_test::near(take(read_f32(value, index_from_linear(shape, i++))), scalar));
}

void convolution_shape_transforms_mean_and_all_gradients() {
    Graph graph;
    auto input = tensor_test::make({1,1,3,3}, {1,2,3,4,5,6,7,8,9});
    auto weights = tensor_test::make({1,1,2,2}, {1,2,0,-1});
    auto bias = tensor_test::make({1}, {2});
    const auto x = take(graph.input(DType::f32, input.shape()));
    const auto w = take(graph.input(DType::f32, weights.shape()));
    const auto b = take(graph.input(DType::f32, bias.shape()));
    const auto convolution = take(graph.operation(GraphOp::conv2d, std::array{x,w,b}));
    GraphParameters transposition;
    transposition.permutation = {0,1,3,2};
    const auto transposed = take(graph.operation(GraphOp::transpose, std::array{convolution}, transposition));
    GraphParameters reshaping;
    reshaping.reshape_shape = {2,2};
    const auto reshaped = take(graph.operation(GraphOp::reshape, std::array{transposed}, reshaping));
    GraphParameters row_mean;
    row_mean.axis = 1;
    const auto rows = take(graph.operation(GraphOp::mean, std::array{reshaped}, row_mean));
    const auto loss = take(graph.operation(GraphOp::mean, std::array{rows}));
    const std::array bindings{InputBinding{x,input.view()}, InputBinding{w,weights.view()}, InputBinding{b,bias.view()}};
    auto results = take(graph.execute(bindings, std::array{convolution,transposed,reshaped,rows,loss,convolution}));
    expect(results[0].view(), {1,1,2,2}, {2,4,8,10});
    expect(results[1].view(), {1,1,2,2}, {2,8,4,10});
    expect(results[2].view(), {2,2}, {2,8,4,10});
    expect(results[3].view(), {2}, {5,7});
    expect(results[4].view(), {}, {6});
    REQUIRE(write_f32(results[0].view(), Shape{0,0,0,0}, 999));
    REQUIRE(tensor_test::at(results[5].view(), {0,0,0,0}) == 2);
    auto gradients = take(differentiate(graph, bindings, loss, std::array{x,w,b,x}));
    expect(gradients[0].view(), {1,1,3,3}, {.25f,.75f,.5f,.25f,.5f,.25f,0,-.25f,-.25f});
    expect(gradients[1].view(), {1,1,2,2}, {3,4,6,7});
    expect(gradients[2].view(), {1}, {1});
    REQUIRE(write_f32(gradients[0].view(), Shape{0,0,0,0}, 999));
    REQUIRE(tensor_test::at(gradients[3].view(), {0,0,0,0}) == .25f);
}

void inverse_noninvolutive_transpose_and_reshape_gradient() {
    Graph graph;
    auto input = take(Tensor::allocate(DType::f32, {2,3,4}));
    auto coefficients = take(Tensor::allocate(DType::f32, {4,6}));
    for (std::size_t i = 0; i != 24; ++i) {
        REQUIRE(write_f32(input.view(), index_from_linear(input.shape(), i), static_cast<float>(i)));
        REQUIRE(write_f32(coefficients.view(), index_from_linear(coefficients.shape(), i), static_cast<float>(i+1)));
    }
    const auto x = take(graph.input(DType::f32, input.shape()));
    GraphParameters permutation;
    permutation.permutation = {1,2,0};
    const auto y = take(graph.operation(GraphOp::transpose, std::array{x}, permutation));
    GraphParameters reshape_parameters;
    reshape_parameters.reshape_shape = {4,6};
    const auto flat = take(graph.operation(GraphOp::reshape, std::array{y}, reshape_parameters));
    const auto c = take(graph.constant(std::move(coefficients)));
    const auto weighted = take(graph.operation(GraphOp::mul, std::array{flat,c}));
    const auto loss = take(graph.operation(GraphOp::sum, std::array{weighted}));
    const std::array bindings{InputBinding{x,input.view()}};
    auto values = take(graph.execute(bindings, std::array{y}));
    auto gradient = take(differentiate(graph, bindings, loss, std::array{x}));
    REQUIRE(values[0].shape() == Shape({3,4,2}));
    for (std::size_t i=0;i<2;++i) for (std::size_t j=0;j<3;++j) for (std::size_t k=0;k<4;++k) {
        REQUIRE(take(read_f32(values[0].view(), Shape{j,k,i})) == static_cast<float>(12*i+4*j+k));
        REQUIRE(take(read_f32(gradient[0].view(), Shape{i,j,k})) == static_cast<float>((4*j+k)*2+i+1));
    }
}

void grouped_convolution_parameters_and_optional_bias() {
    Graph graph;
    auto input = tensor_test::make({1,2,3,3}, {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18});
    auto weights = tensor_test::make({2,1,2,2}, {1,0,0,1,2,0,0,-1});
    const auto x = take(graph.input(DType::f32, input.shape()));
    const auto w = take(graph.input(DType::f32, weights.shape()));
    GraphParameters parameters;
    parameters.convolution.groups = 2;
    parameters.convolution.stride = {2,2};
    parameters.convolution.dilation = {2,2};
    parameters.convolution.padding = {1,0,1,0};
    const auto convolution = take(graph.operation(GraphOp::conv2d, std::array{x,w}, parameters));
    const auto loss = take(graph.operation(GraphOp::sum, std::array{convolution}));
    const std::array bindings{InputBinding{x,input.view()}, InputBinding{w,weights.view()}};
    auto values = take(graph.execute(bindings, std::array{convolution}));
    expect(values[0].view(), {1,2,1,1}, {5,-14});
    auto gradients = take(differentiate(graph, bindings, loss, std::array{x,w}));
    expect(gradients[0].view(), {1,2,3,3}, {0,0,0,0,1,0,0,0,0,0,0,0,0,-1,0,0,0,0});
    expect(gradients[1].view(), {2,1,2,2}, {0,0,0,5,0,0,0,14});
}

void mean_axes_keep_dims_scalar_and_empty() {
    for (bool keep : {false,true}) {
        Graph graph;
        auto input = tensor_test::make({2,3}, {1,2,3,4,5,6});
        const auto x = take(graph.input(DType::f32, input.shape()));
        GraphParameters parameters;
        parameters.axis = 0;
        parameters.keep_dims = keep;
        const auto average = take(graph.operation(GraphOp::mean, std::array{x}, parameters));
        const auto c = take(graph.constant(tensor_test::make({3}, {2,4,6})));
        const auto weighted = take(graph.operation(GraphOp::mul, std::array{average,c}));
        const auto loss = take(graph.operation(GraphOp::sum, std::array{weighted}));
        const std::array bindings{InputBinding{x,input.view()}};
        auto values = take(graph.execute(bindings, std::array{average}));
        expect(values[0].view(), keep ? Shape{1,3} : Shape{3}, {2.5f,3.5f,4.5f});
        auto gradients = take(differentiate(graph, bindings, loss, std::array{x}));
        expect(gradients[0].view(), {2,3}, {1,2,3,1,2,3});
    }
    {
        Graph graph;
        auto input = tensor_test::make({2,3}, {1,2,3,4,5,6});
        const auto x = take(graph.input(DType::f32, input.shape()));
        GraphParameters parameters;
        parameters.keep_dims = true;
        const auto average = take(graph.operation(GraphOp::mean, std::array{x}, parameters));
        const auto loss = take(graph.operation(GraphOp::sum, std::array{average}));
        const std::array bindings{InputBinding{x,input.view()}};
        auto values = take(graph.execute(bindings, std::array{average}));
        expect(values[0].view(), {1,1}, {3.5f});
        auto gradients = take(differentiate(graph, bindings, loss, std::array{x}));
        expect(gradients[0].view(), {2,3}, {1.f/6,1.f/6,1.f/6,1.f/6,1.f/6,1.f/6});
    }
    Graph empty_graph;
    const auto x = take(empty_graph.input(DType::f32, {0,3}));
    GraphParameters parameters;
    parameters.axis = 1;
    const auto average = take(empty_graph.operation(GraphOp::mean, std::array{x}, parameters));
    const auto loss = take(empty_graph.operation(GraphOp::sum, std::array{average}));
    auto input = take(Tensor::allocate(DType::f32, {0,3}));
    auto gradients = take(differentiate(empty_graph, std::array{InputBinding{x,input.view()}}, loss, std::array{x}));
    REQUIRE(gradients[0].shape() == Shape({0,3}));
    REQUIRE(!empty_graph.operation(GraphOp::mean, std::array{x}));
    parameters.axis = 0;
    REQUIRE(!empty_graph.operation(GraphOp::mean, std::array{x}, parameters));
    Graph scalar;
    const auto s = take(scalar.constant(tensor_test::make({}, {7})));
    parameters.axis.reset();
    parameters.keep_dims = true;
    const auto mean = take(scalar.operation(GraphOp::mean, std::array{s}, parameters));
    auto scalar_result = take(scalar.execute({}, std::array{mean}));
    expect(scalar_result[0].view(), {}, {7});
}

void seeded_bias_reduction() {
    Graph graph;
    auto input=tensor_test::make({1,1,1,3},{0,0,0});
    auto weights=tensor_test::make({1,1,1,1},{0});
    auto bias=tensor_test::make({1},{0});
    const auto x=take(graph.input(DType::f32,input.shape()));
    const auto w=take(graph.input(DType::f32,weights.shape()));
    const auto b=take(graph.input(DType::f32,bias.shape()));
    const auto y=take(graph.operation(GraphOp::conv2d,std::array{x,w,b}));
    const std::array bindings{InputBinding{x,input.view()},InputBinding{w,weights.view()},InputBinding{b,bias.view()}};
    auto seed=tensor_test::make({1,1,1,3},{1e10f,1,-1e10f});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x,w,b}));
    expect(grad[0].view(),{1,1,1,3},{0,0,0});
    expect(grad[1].view(),{1,1,1,1},{0});
    expect(grad[2].view(),{1},{1});
    const float max=std::numeric_limits<float>::max();
    auto overflow=tensor_test::make({1,1,1,3},{max,max,0});
    auto failed=differentiate_seeded(graph,bindings,y,overflow.view(),std::array{b});
    REQUIRE(!failed&&failed.error().code==ErrorCode::overflow);
}

void graph_metadata_failures_and_sum_contract() {
    Graph graph;
    const auto x = take(graph.input(DType::f32, {2,3}));
    const auto before = graph.nodes().size();
    GraphParameters parameters;
    parameters.permutation = {0,0};
    REQUIRE(!graph.operation(GraphOp::transpose, std::array{x}, parameters));
    parameters.permutation = {1};
    REQUIRE(!graph.operation(GraphOp::transpose, std::array{x}, parameters));
    parameters.reshape_shape = {5};
    REQUIRE(!graph.operation(GraphOp::reshape, std::array{x}, parameters));
    parameters.axis = 2;
    REQUIRE(!graph.operation(GraphOp::mean, std::array{x}, parameters));
    REQUIRE(!graph.operation(GraphOp::sum, std::array{x}, parameters));
    REQUIRE(graph.nodes().size() == before);
    // The original no-parameter sum remains an all-dimension scalar.
    const auto old_sum = take(graph.operation(GraphOp::sum, std::array{x}));
    REQUIRE(graph.nodes()[old_sum].shape.empty());
    // Explicit axis and keep_dims now form part of the sum contract.
    parameters.axis = 0;
    parameters.keep_dims = true;
    const auto axis_sum = take(graph.operation(GraphOp::sum, std::array{x}, parameters));
    REQUIRE(graph.nodes()[axis_sum].shape == Shape({1,3}));
    const auto input = tensor_test::make({2,3}, {1,2,3,4,5,6});
    const std::array bindings{InputBinding{x,input.view()}};
    const auto values = take(graph.execute(bindings, std::array{old_sum,axis_sum}));
    expect(values[0].view(), {}, {21});
    expect(values[1].view(), {1,3}, {5,7,9});
    auto scalar_grad = take(differentiate(graph, bindings, old_sum, std::array{x}));
    expect(scalar_grad[0].view(), {2,3}, {1,1,1,1,1,1});
    auto coordinates = tensor_test::make({1,3}, {2,3,4});
    const auto w = take(graph.constant(std::move(coordinates)));
    const auto weighted = take(graph.operation(GraphOp::mul, std::array{axis_sum,w}));
    const auto loss = take(graph.operation(GraphOp::sum, std::array{weighted}));
    auto axis_grad = take(differentiate(graph, bindings, loss, std::array{x}));
    expect(axis_grad[0].view(), {2,3}, {2,3,4,2,3,4});
    const auto image = take(graph.input(DType::f32, {1,2,2,2}));
    const auto weights = take(graph.input(DType::f32, {3,1,1,1}));
    parameters = {};
    parameters.convolution.groups = 2;
    REQUIRE(!graph.operation(GraphOp::conv2d, std::array{image,weights}, parameters));
    REQUIRE(!graph.operation(GraphOp::conv2d, std::array{image}));
    const auto valid_weights = take(graph.input(DType::f32, {2,2,1,1}));
    const auto bad_bias = take(graph.input(DType::f32, {1}));
    REQUIRE(!graph.operation(GraphOp::conv2d, std::array{image,valid_weights,bad_bias}));
    const auto integer = take(graph.input(DType::i32, {2,2,1,1}));
    REQUIRE(!graph.operation(GraphOp::conv2d, std::array{image,integer}));
}
} // namespace

int main() {
    convolution_shape_transforms_mean_and_all_gradients();
    inverse_noninvolutive_transpose_and_reshape_gradient();
    grouped_convolution_parameters_and_optional_bias();
    mean_axes_keep_dims_scalar_and_empty();
    graph_metadata_failures_and_sum_contract();
    seeded_bias_reduction();
}
