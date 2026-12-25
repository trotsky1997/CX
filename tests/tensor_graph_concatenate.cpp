// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> data) {
    REQUIRE(v.shape() == shape && elements(shape).value() == data.size());
    std::size_t i = 0;
    for (float item : data) REQUIRE(take(read_f32(v, index_from_linear(shape, i++))) == item);
}
void test_stack() {
    Graph graph;
    auto x = take(graph.input(DType::f32, {2}));
    auto y = take(graph.input(DType::f32, {2}));
    auto wrong_shape = take(graph.input(DType::f32, {3}));
    auto wrong_type = take(graph.input(DType::i32, {2}));
    auto rank_limit = take(graph.input(DType::f32, Shape(max_rank, 1)));
    const auto before = graph.nodes().size();
    GraphParameters p;
    auto missing = graph.operation(GraphOp::stack, std::array{x,y}, p);
    REQUIRE(!missing && missing.error().code == ErrorCode::invalid_axis);
    p.axis = 2;
    auto axis = graph.operation(GraphOp::stack, std::array{x,y}, p);
    REQUIRE(!axis && axis.error().code == ErrorCode::invalid_axis);
    p.axis = 1;
    auto shape = graph.operation(GraphOp::stack, std::array{x,wrong_shape}, p);
    REQUIRE(!shape && shape.error().code == ErrorCode::incompatible_shape);
    auto dtype = graph.operation(GraphOp::stack, std::array{x,wrong_type}, p);
    REQUIRE(!dtype && dtype.error().code == ErrorCode::dtype);
    auto rank = graph.operation(GraphOp::stack, std::array{rank_limit}, p);
    REQUIRE(!rank && rank.error().code == ErrorCode::invalid_shape);
    REQUIRE(graph.nodes().size() == before);
    auto out = take(graph.operation(GraphOp::stack, std::array{x,y,x}, p));
    REQUIRE(graph.nodes()[out].shape == Shape({2,3}));
    auto xv = tensor_test::make({2}, {10,20});
    auto yv = tensor_test::make({2}, {30,40});
    const std::array bindings{InputBinding{x,xv.view()}, InputBinding{y,yv.view()}};
    auto values = take(graph.execute(bindings, std::array{out}));
    check(values[0].view(), {2,3}, {10,30,10,20,40,20});
    auto seed = tensor_test::make({2,3}, {1,2,3,4,5,6});
    auto gradients = take(differentiate_seeded(graph, bindings, out, seed.view(), std::array{x,y}));
    check(gradients[0].view(), {2}, {4,10});
    check(gradients[1].view(), {2}, {2,5});

    Graph scalars;
    auto a = take(scalars.input(DType::f32, {}));
    auto b = take(scalars.input(DType::f32, {}));
    p.axis = 0;
    auto s = take(scalars.operation(GraphOp::stack, std::array{a,b}, p));
    auto av = tensor_test::make({}, {3});
    auto bv = tensor_test::make({}, {4});
    const std::array sb{InputBinding{a,av.view()}, InputBinding{b,bv.view()}};
    auto fwd = take(scalars.execute(sb, std::array{s}));
    check(fwd[0].view(), {2}, {3,4});
    auto loss = take(scalars.operation(GraphOp::sum, std::array{s}));
    auto sg = take(differentiate(scalars,sb,loss,std::array{a,b}));
    check(sg[0].view(), {}, {1});
    check(sg[1].view(), {}, {1});

    Graph empty;
    auto e = take(empty.input(DType::f32, {0}));
    auto es = take(empty.operation(GraphOp::stack, std::array{e,e}, p));
    auto ev = take(Tensor::allocate(DType::f32, {0}));
    auto seed_empty = take(Tensor::allocate(DType::f32, {2,0}));
    const std::array eb{InputBinding{e,ev.view()}};
    auto eg = take(differentiate_seeded(empty,eb,es,seed_empty.view(),std::array{e}));
    check(eg[0].view(), {0}, {});
}

int main() {
    test_stack();
    Graph graph;
    auto x = take(graph.input(DType::f32, {2,1}));
    auto y = take(graph.input(DType::f32, {2,2}));
    auto empty = take(graph.input(DType::f32, {2,0}));
    auto wrong_shape = take(graph.input(DType::f32, {3,2}));
    auto wrong_type = take(graph.input(DType::i32, {2,1}));
    GraphParameters p;
    const auto count = graph.nodes().size();
    auto missing_axis = graph.operation(GraphOp::concatenate, std::array{x,y}, p);
    REQUIRE(!missing_axis && missing_axis.error().code == ErrorCode::invalid_axis);
    p.axis = 1;
    auto wrong = graph.operation(GraphOp::concatenate, std::array{x,wrong_shape}, p);
    REQUIRE(!wrong && wrong.error().code == ErrorCode::incompatible_shape);
    auto dtype = graph.operation(GraphOp::concatenate, std::array{x,wrong_type}, p);
    REQUIRE(!dtype && dtype.error().code == ErrorCode::dtype);
    REQUIRE(!graph.operation(GraphOp::concatenate, std::span<const NodeId>{}, p));
    REQUIRE(graph.nodes().size() == count);
    auto output = take(graph.operation(GraphOp::concatenate, std::array{x,y,empty,x}, p));
    REQUIRE(graph.nodes()[output].shape == Shape({2,4}));
    auto xv = tensor_test::make({2,1}, {10,20});
    auto yv = tensor_test::make({2,2}, {30,40,50,60});
    auto ev = take(Tensor::allocate(DType::f32, {2,0}));
    const std::array bindings{InputBinding{x,xv.view()}, InputBinding{y,yv.view()}, InputBinding{empty,ev.view()}};
    auto forward = take(graph.execute(bindings,std::array{output}));
    check(forward[0].view(), {2,4}, {10,30,40,10,20,50,60,20});
    auto seed = tensor_test::make({2,4}, {1,2,3,4,5,6,7,8});
    auto gradient = take(differentiate_seeded(graph,bindings,output,seed.view(),std::array{x,y,empty}));
    check(gradient[0].view(), {2,1}, {5,13});
    check(gradient[1].view(), {2,2}, {2,3,6,7});
    check(gradient[2].view(), {2,0}, {});

    // Axis zero and single input preserve logical order.
    Graph second;
    auto a = take(second.input(DType::f32, {1,2}));
    auto b = take(second.input(DType::f32, {2,2}));
    p.axis = 0;
    auto single = take(second.operation(GraphOp::concatenate, std::array{a}, p));
    auto together = take(second.operation(GraphOp::concatenate, std::array{single,b}, p));
    auto av = tensor_test::make({1,2}, {1,2});
    auto bv = tensor_test::make({2,2}, {3,4,5,6});
    const std::array sb{InputBinding{a,av.view()}, InputBinding{b,bv.view()}};
    auto values = take(second.execute(sb,std::array{together}));
    check(values[0].view(), {3,2}, {1,2,3,4,5,6});
    auto loss = take(second.operation(GraphOp::sum,std::array{together}));
    auto grads = take(differentiate(second,sb,loss,std::array{a,b}));
    check(grads[0].view(), {1,2}, {1,1});
    check(grads[1].view(), {2,2}, {1,1,1,1});
}
