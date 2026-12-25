// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;

template<class T> T take(Result<T> result) { REQUIRE(result); return std::move(*result); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i = 0;
    for (auto e : expected) {
        const auto actual = take(read_f32(v, index_from_linear(shape, i++)));
        if (std::isnan(e)) REQUIRE(std::isnan(actual));
        else REQUIRE(actual == e);
    }
}
void test_reduce_minimum() {
    Graph graph;
    auto x = take(graph.input(DType::f32, {2,3}));
    GraphParameters axis; axis.axis = 0;
    auto columns = take(graph.operation(GraphOp::reduce_min, std::array{x}, axis));
    GraphParameters global; global.keep_dims = true;
    auto retained = take(graph.operation(GraphOp::reduce_min, std::array{x}, global));
    auto scalar = take(graph.operation(GraphOp::reduce_min, std::array{x}));
    REQUIRE(graph.nodes()[columns].shape == Shape({3}));
    REQUIRE(graph.nodes()[retained].shape == Shape({1,1}));
    REQUIRE(graph.nodes()[scalar].shape.empty());
    auto tensor = tensor_test::make({2,3}, {1,4,2,1,3,5});
    const std::array bindings{InputBinding{x,tensor.view()}};
    auto forward = take(graph.execute(bindings, std::array{columns,retained,scalar}));
    check(forward[0].view(), {3}, {1,3,2});
    check(forward[1].view(), {1,1}, {1});
    check(forward[2].view(), {}, {1});
    auto seed = tensor_test::make({3}, {4,-3,6});
    auto global_seed = tensor_test::make({1,1}, {-2});
    auto g = take(differentiate_seeded(graph, bindings, columns, seed.view(), std::array{x}));
    auto gg = take(differentiate_seeded(graph, bindings, retained, global_seed.view(), std::array{x}));
    auto sg = take(differentiate(graph, bindings, scalar, std::array{x}));
    check(g[0].view(), {2,3}, {2,0,6,2,-3,0});
    check(gg[0].view(), {2,3}, {-1,0,0,-1,0,0});
    check(sg[0].view(), {2,3}, {0.5f,0,0,0.5f,0,0});
    REQUIRE(write_f32(tensor.view(), Shape{0,1}, std::numeric_limits<float>::quiet_NaN()));
    auto ng = take(differentiate_seeded(graph, bindings, columns, seed.view(), std::array{x}));
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    check(ng[0].view(), {2,3}, {2,nan,6,2,nan,0});

    auto before = graph.nodes().size();
    axis.axis = 2;
    auto invalid = graph.operation(GraphOp::reduce_min, std::array{x}, axis);
    REQUIRE(!invalid && invalid.error().code == ErrorCode::invalid_axis && graph.nodes().size() == before);
    Graph empty;
    auto e = take(empty.input(DType::f32, {2,0}));
    axis.axis = 1;
    auto none = empty.operation(GraphOp::reduce_min, std::array{e}, axis);
    REQUIRE(!none && none.error().code == ErrorCode::invalid_shape);
    axis.axis = 0;
    auto zero_columns = take(empty.operation(GraphOp::reduce_min, std::array{e}, axis));
    auto e_owner = take(Tensor::allocate(DType::f32, {2,0}));
    auto e_seed = take(Tensor::allocate(DType::f32, {0}));
    const std::array eb{InputBinding{e,e_owner.view()}};
    auto eg = take(differentiate_seeded(empty, eb, zero_columns, e_seed.view(), std::array{e}));
    check(eg[0].view(), {2,0}, {});
}

int main() {
    test_reduce_minimum();
    Graph graph;
    auto x = take(graph.input(DType::f32, {2,3}));
    GraphParameters axis; axis.axis = 1;
    auto rows = take(graph.operation(GraphOp::reduce_max, std::array{x}, axis));
    axis.keep_dims = true;
    auto kept = take(graph.operation(GraphOp::reduce_max, std::array{x}, axis));
    auto total = take(graph.operation(GraphOp::reduce_max, std::array{x}));
    REQUIRE(graph.nodes()[rows].shape == Shape({2}));
    REQUIRE(graph.nodes()[kept].shape == Shape({2,1}));
    REQUIRE(graph.nodes()[total].shape.empty());
    auto before = graph.nodes().size();
    axis.axis = 2;
    auto invalid = graph.operation(GraphOp::reduce_max, std::array{x}, axis);
    REQUIRE(!invalid && invalid.error().code == ErrorCode::invalid_axis && graph.nodes().size() == before);
    auto tensor = tensor_test::make({2,3}, {5,1,5,2,8,7});
    const std::array bindings{InputBinding{x,tensor.view()}};
    auto forward = take(graph.execute(bindings, std::array{rows,kept,total}));
    check(forward[0].view(), {2}, {5,8});
    check(forward[1].view(), {2,1}, {5,8});
    check(forward[2].view(), {}, {8});
    auto seed = tensor_test::make({2}, {4,-3});
    auto kept_seed = tensor_test::make({2,1}, {4,-3});
    auto g = take(differentiate_seeded(graph, bindings, rows, seed.view(), std::array{x}));
    auto kg = take(differentiate_seeded(graph, bindings, kept, kept_seed.view(), std::array{x}));
    check(g[0].view(), {2,3}, {2,0,2,0,-3,0});
    check(kg[0].view(), {2,3}, {2,0,2,0,-3,0});
    auto scalar = take(differentiate(graph, bindings, total, std::array{x}));
    check(scalar[0].view(), {2,3}, {0,0,0,0,1,0});
    REQUIRE(write_f32(tensor.view(), Shape{0,0}, std::numeric_limits<float>::quiet_NaN()));
    auto ng = take(differentiate_seeded(graph, bindings, rows, seed.view(), std::array{x}));
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    check(ng[0].view(), {2,3}, {nan,nan,nan,0,-3,0});

    Graph empty;
    auto e = take(empty.input(DType::f32, {0,2}));
    axis.axis = 1; axis.keep_dims = false;
    auto zero_rows = take(empty.operation(GraphOp::reduce_max, std::array{e}, axis));
    REQUIRE(empty.nodes()[zero_rows].shape == Shape({0}));
    axis.axis = 0;
    auto none = empty.operation(GraphOp::reduce_max, std::array{e}, axis);
    REQUIRE(!none && none.error().code == ErrorCode::invalid_shape);
    auto e_owner = take(Tensor::allocate(DType::f32, {0,2}));
    auto e_seed = take(Tensor::allocate(DType::f32, {0}));
    const std::array eb{InputBinding{e,e_owner.view()}};
    auto eg = take(differentiate_seeded(empty, eb, zero_rows, e_seed.view(), std::array{e}));
    check(eg[0].view(), {0,2}, {});
}
