// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> data) {
    REQUIRE(v.shape() == shape && elements(shape).value() == data.size());
    std::size_t i = 0;
    for (float item : data) REQUIRE(take(read_f32(v,index_from_linear(shape,i++))) == item);
}
int main() {
    Graph graph;
    auto x = take(graph.input(DType::f32,{2,5}));
    const auto before = graph.nodes().size();
    GraphParameters p;
    auto missing = graph.operation(GraphOp::slice,std::array{x},p);
    REQUIRE(!missing && missing.error().code == ErrorCode::invalid_axis);
    p.axis=1; p.slice_first=1; p.slice_last=5; p.slice_step=0;
    auto zero_step=graph.operation(GraphOp::slice,std::array{x},p);
    REQUIRE(!zero_step && zero_step.error().code == ErrorCode::invalid_shape);
    p.slice_step=2; p.slice_last=6;
    auto beyond=graph.operation(GraphOp::slice,std::array{x},p);
    REQUIRE(!beyond && beyond.error().code == ErrorCode::bounds);
    p.slice_last=0;
    auto reversed=graph.operation(GraphOp::slice,std::array{x},p);
    REQUIRE(!reversed && reversed.error().code == ErrorCode::bounds && graph.nodes().size() == before);
    p.slice_last=5;
    auto out=take(graph.operation(GraphOp::slice,std::array{x},p));
    REQUIRE(graph.nodes()[out].shape == Shape({2,2}));
    auto xv=tensor_test::make({2,5},{1,2,3,4,5,6,7,8,9,10});
    const std::array bindings{InputBinding{x,xv.view()}};
    auto forward=take(graph.execute(bindings,std::array{out}));
    check(forward[0].view(),{2,2},{2,4,7,9});
    auto seed=tensor_test::make({2,2},{10,20,30,40});
    auto grad=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{x}));
    check(grad[0].view(),{2,5},{0,10,0,20,0,0,30,0,40,0});

    p.slice_first=5; p.slice_last=5;
    auto empty=take(graph.operation(GraphOp::slice,std::array{x},p));
    REQUIRE(graph.nodes()[empty].shape == Shape({2,0}));
    auto e_seed=take(Tensor::allocate(DType::f32,{2,0}));
    auto empty_forward=take(graph.execute(bindings,std::array{empty}));
    check(empty_forward[0].view(),{2,0},{});
    auto empty_grad=take(differentiate_seeded(graph,bindings,empty,e_seed.view(),std::array{x}));
    check(empty_grad[0].view(),{2,5},{0,0,0,0,0,0,0,0,0,0});

    Graph zero;
    auto e=take(zero.input(DType::f32,{0,5}));
    p.slice_first=1; p.slice_last=5;
    auto e_out=take(zero.operation(GraphOp::slice,std::array{e},p));
    auto ev=take(Tensor::allocate(DType::f32,{0,5}));
    const std::array eb{InputBinding{e,ev.view()}};
    auto zf=take(zero.execute(eb,std::array{e_out}));
    check(zf[0].view(),{0,2},{});
    auto zs=take(Tensor::allocate(DType::f32,{0,2}));
    auto zg=take(differentiate_seeded(zero,eb,e_out,zs.view(),std::array{e}));
    check(zg[0].view(),{0,5},{});
}
