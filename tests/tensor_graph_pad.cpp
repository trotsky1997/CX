// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> data) {
    REQUIRE(v.shape() == shape && elements(shape).value() == data.size());
    std::size_t i = 0;
    for (float item : data) REQUIRE(take(read_f32(v, index_from_linear(shape, i++))) == item);
}
int main() {
    Graph graph;
    const auto x = take(graph.input(DType::f32,{2,2}));
    const auto wrong_type = take(graph.input(DType::i32,{2,2}));
    GraphParameters p;
    const auto before = graph.nodes().size();
    auto mismatch = graph.operation(GraphOp::pad, std::array{x}, p);
    REQUIRE(!mismatch && mismatch.error().code == ErrorCode::invalid_shape);
    p.padding_before = {1,0};
    p.padding_after = {0,1};
    p.padding_value = -1;
    auto dtype = graph.operation(GraphOp::pad, std::array{wrong_type}, p);
    REQUIRE(!dtype && dtype.error().code == ErrorCode::dtype);
    auto overflow = p;
    overflow.padding_before[0] = (std::numeric_limits<std::size_t>::max)();
    auto too_large = graph.operation(GraphOp::pad,std::array{x},overflow);
    REQUIRE(!too_large && too_large.error().code == ErrorCode::overflow);
    REQUIRE(graph.nodes().size() == before);
    const auto output = take(graph.operation(GraphOp::pad,std::array{x},p));
    REQUIRE(graph.nodes()[output].shape == Shape({3,3}));
    auto input = tensor_test::make({2,2},{10,20,30,40});
    auto seed = tensor_test::make({3,3},{1,2,3,4,5,6,7,8,9});
    const std::array bindings{InputBinding{x,input.view()}};
    auto forward = take(graph.execute(bindings,std::array{output}));
    check(forward[0].view(),{3,3},{-1,-1,-1,10,20,-1,30,40,-1});
    auto grad = take(differentiate_seeded(graph,bindings,output,seed.view(),std::array{x}));
    check(grad[0].view(),{2,2},{4,5,7,8});

    Graph scalar;
    auto a = take(scalar.input(DType::f32,{}));
    auto a_pad = take(scalar.operation(GraphOp::pad,std::array{a}));
    auto av = tensor_test::make({}, {7});
    const std::array sb{InputBinding{a,av.view()}};
    auto scalar_forward = take(scalar.execute(sb,std::array{a_pad}));
    check(scalar_forward[0].view(),{},{7});
    auto scalar_grad = take(differentiate(scalar,sb,a_pad,std::array{a}));
    check(scalar_grad[0].view(),{},{1});

    Graph empty;
    auto e = take(empty.input(DType::f32,{0,2}));
    p.padding_before = {1,0}; p.padding_after = {0,0}; p.padding_value = 5;
    auto e_pad = take(empty.operation(GraphOp::pad,std::array{e},p));
    auto ev = take(Tensor::allocate(DType::f32,{0,2}));
    auto e_seed = tensor_test::make({1,2},{2,3});
    const std::array eb{InputBinding{e,ev.view()}};
    auto e_forward = take(empty.execute(eb,std::array{e_pad}));
    check(e_forward[0].view(),{1,2},{5,5});
    auto e_grad = take(differentiate_seeded(empty,eb,e_pad,e_seed.view(),std::array{e}));
    check(e_grad[0].view(),{0,2},{});
}
