// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i=0;
    for(float value:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==value);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,4}));
    auto integer=take(graph.input(DType::i32,{2,4}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    auto missing=graph.operation(GraphOp::index_select,std::array{x},p);
    REQUIRE(!missing && missing.error().code == ErrorCode::invalid_axis);
    p.axis=1; p.selected_indices={-1};
    auto negative=graph.operation(GraphOp::index_select,std::array{x},p);
    REQUIRE(!negative && negative.error().code == ErrorCode::index);
    p.selected_indices={4};
    auto beyond=graph.operation(GraphOp::index_select,std::array{x},p);
    REQUIRE(!beyond && beyond.error().code == ErrorCode::index);
    p.selected_indices={3,1,3};
    auto dtype=graph.operation(GraphOp::index_select,std::array{integer},p);
    REQUIRE(!dtype && dtype.error().code == ErrorCode::dtype && graph.nodes().size()==before);
    auto y=take(graph.operation(GraphOp::index_select,std::array{x},p));
    REQUIRE(graph.nodes()[y].shape == Shape({2,3}));
    // Mutation of the caller's index metadata cannot change the graph.
    p.selected_indices={0};
    auto xv=tensor_test::make({2,4},{1,2,3,4,5,6,7,8});
    const std::array bindings{InputBinding{x,xv.view()}};
    auto fwd=take(graph.execute(bindings,std::array{y}));
    check(fwd[0].view(),{2,3},{4,2,4,8,6,8});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x}));
    check(grad[0].view(),{2,4},{0,2,0,4,0,5,0,10});

    // Group repeated indices before converting the sum to F32; cancellation
    // of large terms must not lose an intervening small seed value.
    p.selected_indices={1,1,1};
    auto repeated=take(graph.operation(GraphOp::index_select,std::array{x},p));
    auto precision_seed=tensor_test::make({2,3},{1e10f,1,-1e10f,-1e10f,2,1e10f});
    auto precise=take(differentiate_seeded(graph,bindings,repeated,precision_seed.view(),std::array{x}));
    check(precise[0].view(),{2,4},{0,1,0,0,0,2,0,0});
    p.selected_indices={};
    auto empty=take(graph.operation(GraphOp::index_select,std::array{x},p));
    auto ef=take(graph.execute(bindings,std::array{empty}));
    check(ef[0].view(),{2,0},{});
    auto es=take(Tensor::allocate(DType::f32,{2,0}));
    auto eg=take(differentiate_seeded(graph,bindings,empty,es.view(),std::array{x}));
    check(eg[0].view(),{2,4},{0,0,0,0,0,0,0,0});

    Graph zero;
    auto z=take(zero.input(DType::f32,{0,2}));
    p.axis=0; p.selected_indices={};
    auto zz=take(zero.operation(GraphOp::index_select,std::array{z},p));
    auto zv=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array zb{InputBinding{z,zv.view()}};
    auto zf=take(zero.execute(zb,std::array{zz}));
    check(zf[0].view(),{0,2},{});
    auto zg=take(differentiate_seeded(zero,zb,zz,zv.view(),std::array{z}));
    check(zg[0].view(),{0,2},{});
}
