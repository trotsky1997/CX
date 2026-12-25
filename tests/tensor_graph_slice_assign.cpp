// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(float value:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==value);
}
int main() {
    Graph graph;
    auto base=take(graph.input(DType::f32,{2,5}));
    auto value=take(graph.input(DType::f32,{2,2}));
    auto empty=take(graph.input(DType::f32,{2,0}));
    auto integer=take(graph.input(DType::i32,{2,2}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    auto missing=graph.operation(GraphOp::slice_assign,std::array{base,value},p);
    REQUIRE(!missing && missing.error().code==ErrorCode::invalid_axis);
    p.axis=1; p.slice_first=1; p.slice_last=5; p.slice_step=0;
    auto zero=graph.operation(GraphOp::slice_assign,std::array{base,value},p);
    REQUIRE(!zero && zero.error().code==ErrorCode::invalid_shape);
    p.slice_step=2; p.slice_last=6;
    auto beyond=graph.operation(GraphOp::slice_assign,std::array{base,value},p);
    REQUIRE(!beyond && beyond.error().code==ErrorCode::bounds);
    p.slice_last=5;
    auto wrong=graph.operation(GraphOp::slice_assign,std::array{base,base},p);
    REQUIRE(!wrong && wrong.error().code==ErrorCode::incompatible_shape);
    auto dtype=graph.operation(GraphOp::slice_assign,std::array{base,integer},p);
    REQUIRE(!dtype && dtype.error().code==ErrorCode::dtype && graph.nodes().size()==before);
    auto y=take(graph.operation(GraphOp::slice_assign,std::array{base,value},p));
    REQUIRE(graph.nodes()[y].shape==Shape({2,5}));
    auto bv=tensor_test::make({2,5},{1,2,3,4,5,6,7,8,9,10});
    auto vv=tensor_test::make({2,2},{100,200,300,400});
    auto ev=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array bindings{InputBinding{base,bv.view()},InputBinding{value,vv.view()},InputBinding{empty,ev.view()}};
    auto fwd=take(graph.execute(bindings,std::array{y}));
    check(fwd[0].view(),{2,5},{1,100,3,200,5,6,300,8,400,10});
    check(bv.view(),{2,5},{1,2,3,4,5,6,7,8,9,10});
    auto seed=tensor_test::make({2,5},{1,2,3,4,5,6,7,8,9,10});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{base,value}));
    check(grad[0].view(),{2,5},{1,0,3,0,5,6,0,8,0,10});
    check(grad[1].view(),{2,2},{2,4,7,9});

    p.slice_first=5; p.slice_last=5;
    auto same=take(graph.operation(GraphOp::slice_assign,std::array{base,empty},p));
    auto ef=take(graph.execute(bindings,std::array{same}));
    check(ef[0].view(),{2,5},{1,2,3,4,5,6,7,8,9,10});
    auto eg=take(differentiate_seeded(graph,bindings,same,seed.view(),std::array{base,empty}));
    check(eg[0].view(),{2,5},{1,2,3,4,5,6,7,8,9,10});
    check(eg[1].view(),{2,0},{});

    p.slice_first=0; p.slice_last=5; p.slice_step=1;
    auto alias=take(graph.operation(GraphOp::slice_assign,std::array{base,base},p));
    auto ag=take(differentiate_seeded(graph,bindings,alias,seed.view(),std::array{base}));
    check(ag[0].view(),{2,5},{1,2,3,4,5,6,7,8,9,10});
}
