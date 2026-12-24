// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/cuda_buffer.hpp>
#include <cx/tensor/cuda_graph.hpp>
#include <array>
#include <cmath>
#include <stop_token>

using namespace cx::tensor;

int main() {
    Graph graph;
    auto x = graph.input(DType::f32, {2, 2});
    auto unused = graph.input(DType::f32, {10});
    auto two = graph.constant(tensor_test::make({}, {2}));
    REQUIRE(x);
    REQUIRE(unused);
    REQUIRE(two);
    auto added = graph.operation(GraphOp::add, std::array{*x, *two});
    auto scaled = graph.operation(GraphOp::mul, std::array{*added, *two});
    REQUIRE(added);
    REQUIRE(scaled);
    auto product = graph.operation(GraphOp::matmul, std::array{*scaled, *x});
    REQUIRE(product);
    auto total = graph.operation(GraphOp::sum, std::array{*product});
    auto unsupported = graph.operation(GraphOp::div, std::array{*x,*two});
    auto relu = graph.operation(GraphOp::relu, std::array{*x});
    GraphParameters row_parameters; row_parameters.axis=1;
    auto probabilities=graph.operation(GraphOp::softmax,std::array{*relu},row_parameters);
    REQUIRE(total);
    REQUIRE(unsupported);
    REQUIRE(relu);
    REQUIRE(probabilities);

    auto owner = tensor_test::make({2, 2}, {1, 2, 3, 4});
    auto layout = transpose(owner.layout(), std::array<std::size_t, 2>{1, 0});
    REQUIRE(layout);
    const std::array bindings{InputBinding{*x, {*layout, owner.view().storage}}};
    REQUIRE(!execute_cuda_graph(graph, {}, std::array{*total}));
    REQUIRE(!execute_cuda_graph(graph, std::array{bindings[0], bindings[0]}, std::array{*x}));
    REQUIRE(!execute_cuda_graph(graph, bindings, std::array{NodeId{999}}));
    REQUIRE(!execute_cuda_graph(graph, bindings, std::array{*unsupported}));

    std::stop_source cancellation;
    cancellation.request_stop();
    auto cancelled = execute_cuda_graph(graph, bindings, std::array{*total}, cancellation.get_token());
    REQUIRE(!cancelled);
    REQUIRE(cancelled.error().code == ErrorCode::cancelled);

    auto host = execute_cuda_graph(graph, bindings, std::array{*x, *two, *x});
    REQUIRE(host);
    REQUIRE(host->size() == 3);
    REQUIRE(tensor_test::at((*host)[0].view(), {0, 1}) == 3);
    REQUIRE(write_f32((*host)[0].view(), Shape{0, 0}, 99));
    REQUIRE(tensor_test::at((*host)[2].view(), {0, 0}) == 1);

    GraphParameters permutation; permutation.permutation = {1,0};
    auto transposed = graph.operation(GraphOp::transpose, std::array{*x}, permutation);
    GraphParameters reshaping; reshaping.reshape_shape = {1,1,2,2};
    auto image = graph.operation(GraphOp::reshape, std::array{*x}, reshaping);
    auto mean = graph.operation(GraphOp::mean, std::array{*x});
    auto kernel = graph.constant(tensor_test::make({1,1,1,1}, {1}));
    REQUIRE(transposed && image && mean && kernel);
    auto convolution = graph.operation(GraphOp::conv2d, std::array{*image,*kernel});
    REQUIRE(convolution);
    GraphParameters pooling;
    pooling.pooling.kernel_h = pooling.pooling.kernel_w = 2;
    auto maximum = graph.operation(GraphOp::max_pool2d, std::array{*image}, pooling);
    auto average = graph.operation(GraphOp::average_pool2d, std::array{*image}, pooling);
    REQUIRE(maximum && average);
    for (auto output : {*transposed,*image,*mean,*convolution,*maximum,*average}) {
        auto boundary = execute_cuda_graph(graph, bindings, std::array{output});
        REQUIRE(!boundary && boundary.error().code == ErrorCode::unsupported);
    }
    REQUIRE(execute_cuda_graph(graph, bindings, std::array{*x}));

    auto count = cuda_device_count();
    if (!count || *count == 0) return 77;
    auto normalized=execute_cuda_graph(graph,bindings,std::array{*probabilities});
    REQUIRE(normalized);
    const auto row_sum=tensor_test::at(normalized->front().view(),{0,0})+tensor_test::at(normalized->front().view(),{0,1});
    REQUIRE(std::abs(row_sum-1.0f)<1e-5f);

    auto result = execute_cuda_graph(graph, bindings, std::array{*scaled, *total, *product, *scaled});
    REQUIRE(result);
    REQUIRE(result->size() == 4);
    REQUIRE(tensor_test::at((*result)[0].view(), {0, 0}) == 6);
    REQUIRE(tensor_test::at((*result)[0].view(), {0, 1}) == 10);
    // Multiplication of [[6, 10], [8, 12]] by the transposed input [[1, 3], [2, 4]].
    REQUIRE(tensor_test::at((*result)[2].view(), {0, 0}) == 26);
    REQUIRE(tensor_test::at((*result)[2].view(), {0, 1}) == 58);
    REQUIRE(tensor_test::at((*result)[2].view(), {1, 0}) == 32);
    REQUIRE(tensor_test::at((*result)[2].view(), {1, 1}) == 72);
    REQUIRE(tensor_test::at((*result)[1].view(), {}) == 188);
    REQUIRE(write_f32((*result)[0].view(), Shape{0, 0}, 99));
    REQUIRE(tensor_test::at((*result)[3].view(), {0, 0}) == 6);
}
