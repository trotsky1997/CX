// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>

using namespace cx::tensor;

int main() {
    Graph graph;
    auto source = graph.input(DType::f32, Shape{2, 3});
    REQUIRE(source);

    GraphParameters reduce_columns;
    reduce_columns.axis = 1;
    auto row_sums = graph.operation(GraphOp::sum, std::array{*source}, reduce_columns);
    REQUIRE(row_sums);
    REQUIRE(graph.nodes()[*row_sums].shape == Shape({2}));

    auto kept_graph = Graph{};
    auto kept_source = kept_graph.input(DType::f32, Shape{2, 3});
    REQUIRE(kept_source);
    reduce_columns.keep_dims = true;
    auto kept_sums = kept_graph.operation(GraphOp::sum, std::array{*kept_source}, reduce_columns);
    REQUIRE(kept_sums);
    REQUIRE(kept_graph.nodes()[*kept_sums].shape == Shape({2, 1}));

    auto invalid_axis_graph = Graph{};
    auto invalid_source = invalid_axis_graph.input(DType::f32, Shape{2, 3});
    REQUIRE(invalid_source);
    GraphParameters out_of_rank;
    out_of_rank.axis = 2;
    auto invalid_sum = invalid_axis_graph.operation(GraphOp::sum, std::array{*invalid_source}, out_of_rank);
    REQUIRE(!invalid_sum && invalid_sum.error().code == ErrorCode::invalid_axis);

    auto input = tensor_test::make(Shape{2, 3}, {1, 2, 3, 4, 5, 6});
    std::array bindings{InputBinding{*source, input.view()}};
    std::array outputs{*row_sums};
    auto result = graph.execute(bindings, outputs);
    REQUIRE(result);
    REQUIRE((*result)[0].view().layout.shape == Shape({2}));
    REQUIRE(tensor_test::near(tensor_test::at((*result)[0].view(), {0}), 6.0f));
    REQUIRE(tensor_test::near(tensor_test::at((*result)[0].view(), {1}), 15.0f));

    std::array kept_bindings{InputBinding{*kept_source, input.view()}};
    std::array kept_outputs{*kept_sums};
    auto kept_result = kept_graph.execute(kept_bindings, kept_outputs);
    REQUIRE(kept_result);
    REQUIRE((*kept_result)[0].view().layout.shape == Shape({2, 1}));
    REQUIRE(tensor_test::near(tensor_test::at((*kept_result)[0].view(), {0, 0}), 6.0f));
    REQUIRE(tensor_test::near(tensor_test::at((*kept_result)[0].view(), {1, 0}), 15.0f));

    Graph gradient_graph;
    auto gradient_source = gradient_graph.input(DType::f32, Shape{2, 3});
    REQUIRE(gradient_source);
    GraphParameters gradient_axis;
    gradient_axis.axis = 1;
    auto gradient_rows = gradient_graph.operation(GraphOp::sum, std::array{*gradient_source}, gradient_axis);
    REQUIRE(gradient_rows);
    auto weights = gradient_graph.constant(tensor_test::make(Shape{2}, {2, 3}));
    REQUIRE(weights);
    auto weighted_rows = gradient_graph.operation(GraphOp::mul, std::array{*gradient_rows, *weights});
    REQUIRE(weighted_rows);
    auto scalar_loss = gradient_graph.operation(GraphOp::sum, std::array{*weighted_rows});
    REQUIRE(scalar_loss);
    REQUIRE(gradient_graph.nodes()[*scalar_loss].shape.empty());

    std::array gradient_bindings{InputBinding{*gradient_source, input.view()}};
    std::array wrt{*gradient_source};
    auto gradients = differentiate(gradient_graph, gradient_bindings, *scalar_loss, wrt);
    REQUIRE(gradients);
    REQUIRE(gradients->size() == 1);
    REQUIRE((*gradients)[0].view().layout.shape == Shape({2, 3}));
    REQUIRE(tensor_test::at((*gradients)[0].view(), {0, 0}) == 2.0f);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {0, 1}) == 2.0f);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {0, 2}) == 2.0f);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {1, 0}) == 3.0f);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {1, 1}) == 3.0f);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {1, 2}) == 3.0f);
}
