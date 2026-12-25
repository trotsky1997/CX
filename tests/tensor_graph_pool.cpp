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
GraphParameters kernel_two(bool padding = false) {
    GraphParameters parameters;
    parameters.pooling.kernel_h = parameters.pooling.kernel_w = 2;
    if (padding) parameters.pooling.padding_top = parameters.pooling.padding_left = 1;
    return parameters;
}
void branch_accumulation_uses_actual_forward_and_both_derivatives() {
    Graph graph;
    auto owner = tensor_test::make({1,1,2,2}, {1,2,3,4});
    const auto input = take(graph.input(DType::f32, owner.shape()));
    const auto maximum = take(graph.operation(GraphOp::max_pool2d, std::array{input}, kernel_two()));
    const auto average = take(graph.operation(GraphOp::average_pool2d, std::array{input}, kernel_two()));
    const auto max_loss = take(graph.operation(GraphOp::sum, std::array{maximum}));
    const auto average_loss = take(graph.operation(GraphOp::sum, std::array{average}));
    const auto loss = take(graph.operation(GraphOp::add, std::array{max_loss,average_loss}));
    const std::array bindings{InputBinding{input,owner.view()}};
    auto values = take(graph.execute(bindings, std::array{maximum,average,loss}));
    expect(values[0].view(), {1,1,1,1}, {4});
    expect(values[1].view(), {1,1,1,1}, {2.5f});
    expect(values[2].view(), {}, {6.5f});
    auto gradients = take(differentiate(graph, bindings, loss, std::array{input,input}));
    expect(gradients[0].view(), {1,1,2,2}, {.25f,.25f,.25f,1.25f});
    REQUIRE(write_f32(gradients[0].view(), Shape{0,0,0,0}, 999));
    REQUIRE(tensor_test::at(gradients[1].view(), {0,0,0,0}) == .25f);
}
void padded_average_option_changes_forward_and_gradient() {
    for (bool include : {false,true}) {
        Graph graph;
        auto owner = tensor_test::make({1,1,2,2}, {1,2,3,4});
        const auto input = take(graph.input(DType::f32, owner.shape()));
        auto parameters = kernel_two(true);
        parameters.pooling.count_include_pad = include;
        const auto average = take(graph.operation(GraphOp::average_pool2d, std::array{input}, parameters));
        const auto loss = take(graph.operation(GraphOp::mean, std::array{average}));
        const std::array bindings{InputBinding{input,owner.view()}};
        auto values = take(graph.execute(bindings, std::array{average,loss}));
        if (include) {
            expect(values[0].view(), {1,1,2,2}, {.25f,.75f,1,2.5f});
            expect(values[1].view(), {}, {1.125f});
        } else {
            expect(values[0].view(), {1,1,2,2}, {1,1.5f,2,2.5f});
            expect(values[1].view(), {}, {1.75f});
        }
        auto gradients = take(differentiate(graph, bindings, loss, std::array{input}));
        if (include) expect(gradients[0].view(), {1,1,2,2}, {.25f,.125f,.125f,.0625f});
        else expect(gradients[0].view(), {1,1,2,2}, {.5625f,.1875f,.1875f,.0625f});
    }
}
void first_max_ties_and_nan_unavailable() {
    Graph graph;
    auto owner = tensor_test::make({1,1,2,2}, {5,5,5,5});
    const auto input = take(graph.input(DType::f32, owner.shape()));
    const auto maximum = take(graph.operation(GraphOp::max_pool2d, std::array{input}, kernel_two()));
    GraphParameters scalar;
    const auto loss = take(graph.operation(GraphOp::reshape, std::array{maximum}, scalar));
    const std::array bindings{InputBinding{input,owner.view()}};
    auto gradients = take(differentiate(graph, bindings, loss, std::array{input}));
    expect(gradients[0].view(), {1,1,2,2}, {1,0,0,0});
    REQUIRE(write_f32(owner.view(), Shape{0,0,0,1}, std::numeric_limits<float>::quiet_NaN()));
    auto unavailable = differentiate(graph, bindings, loss, std::array{input});
    REQUIRE(!unavailable && unavailable.error().code == ErrorCode::unsupported);
}
void empty_output_and_invalid_graph_metadata() {
    Graph graph;
    auto owner = tensor_test::make({1,1,1,1}, {9});
    const auto input = take(graph.input(DType::f32, owner.shape()));
    const auto average = take(graph.operation(GraphOp::average_pool2d, std::array{input}, kernel_two()));
    const auto loss = take(graph.operation(GraphOp::sum, std::array{average}));
    const std::array bindings{InputBinding{input,owner.view()}};
    auto values = take(graph.execute(bindings, std::array{average,loss}));
    REQUIRE(values[0].shape() == Shape({1,1,0,0}));
    expect(values[1].view(), {}, {0});
    auto gradients = take(differentiate(graph, bindings, loss, std::array{input}));
    expect(gradients[0].view(), {1,1,1,1}, {0});
    const auto rank_two = take(graph.input(DType::f32, {2,2}));
    REQUIRE(!graph.operation(GraphOp::max_pool2d, std::array{rank_two}, kernel_two()));
    REQUIRE(!graph.operation(GraphOp::average_pool2d, std::array{input,input}, kernel_two()));
    auto invalid = kernel_two();
    invalid.pooling.stride_w = 0;
    const auto count = graph.nodes().size();
    REQUIRE(!graph.operation(GraphOp::max_pool2d, std::array{input}, invalid));
    REQUIRE(graph.nodes().size() == count);
}
void actual_seeded_overlapping_residual() {
    Graph graph;
    auto data=tensor_test::make({1,1,1,5},{0,1,9,1,0});
    auto input=take(graph.input(DType::f32,data.shape()));
    GraphParameters params;params.pooling.kernel_h=1;params.pooling.kernel_w=3;
    auto maximum=take(graph.operation(GraphOp::max_pool2d,std::array{input},params));
    auto average=take(graph.operation(GraphOp::average_pool2d,std::array{input},params));
    const std::array bindings{InputBinding{input,data.view()}};
    auto output=take(graph.execute(bindings,std::array{maximum,average}));
    expect(output[0].view(),{1,1,1,3},{9,9,9});
    expect(output[1].view(),{1,1,1,3},{10.0f/3,11.0f/3,10.0f/3});
    const auto huge=std::numeric_limits<float>::max();
    auto upstream=tensor_test::make({1,1,1,3},{huge,1,-huge});
    auto vm=take(differentiate_seeded(graph,bindings,maximum,upstream.view(),std::array{input}));
    auto va=take(differentiate_seeded(graph,bindings,average,upstream.view(),std::array{input}));
    expect(vm[0].view(),{1,1,1,5},{0,0,1,0,0});
    REQUIRE(tensor_test::at(va[0].view(),{0,0,0,2})==1.0f/3);
    REQUIRE(write_f32(upstream.view(),Shape{0,0,0,1},7));
    REQUIRE(tensor_test::at(vm[0].view(),{0,0,0,2})==1);
    REQUIRE(tensor_test::at(va[0].view(),{0,0,0,2})==1.0f/3);
}
} // namespace

int main() {
    branch_accumulation_uses_actual_forward_and_both_derivatives();
    padded_average_option_changes_forward_and_gradient();
    first_max_ties_and_nan_unavailable();
    empty_output_and_invalid_graph_metadata();
    actual_seeded_overlapping_residual();
}
