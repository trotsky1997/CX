// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(float value:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==value);
}
int main() {
    Graph graph;
    auto base=take(graph.input(DType::f32,{2,3}));
    auto updates=take(graph.input(DType::f32,{2,3}));
    auto empty=take(graph.input(DType::f32,{2,0}));
    auto wrong_shape=take(graph.input(DType::f32,{1,3}));
    auto integer=take(graph.input(DType::i32,{2,3}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    auto missing=graph.operation(GraphOp::scatter_add,std::array{base,updates},p);
    REQUIRE(!missing && missing.error().code==ErrorCode::invalid_axis);
    p.axis=1; p.selected_indices={2,0,2};
    auto shape=graph.operation(GraphOp::scatter_add,std::array{base,wrong_shape},p);
    REQUIRE(!shape && shape.error().code==ErrorCode::incompatible_shape);
    auto dtype=graph.operation(GraphOp::scatter_add,std::array{base,integer},p);
    REQUIRE(!dtype && dtype.error().code==ErrorCode::dtype);
    p.selected_indices={2,-1,2};
    auto negative=graph.operation(GraphOp::scatter_add,std::array{base,updates},p);
    REQUIRE(!negative && negative.error().code==ErrorCode::index);
    p.selected_indices={2,3,2};
    auto beyond=graph.operation(GraphOp::scatter_add,std::array{base,updates},p);
    REQUIRE(!beyond && beyond.error().code==ErrorCode::index);
    REQUIRE(!graph.operation(GraphOp::scatter_add,std::array{base},p));
    REQUIRE(graph.nodes().size()==before);

    p.selected_indices={2,0,2};
    auto out=take(graph.operation(GraphOp::scatter_add,std::array{base,updates},p));
    REQUIRE(graph.nodes()[out].shape==Shape({2,3}));
    auto b=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto u=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto e=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array bindings{InputBinding{base,b.view()},InputBinding{updates,u.view()},InputBinding{empty,e.view()}};
    auto fwd=take(graph.execute(bindings,std::array{out}));
    check(fwd[0].view(),{2,3},{3,2,7,9,5,16});
    check(b.view(),{2,3},{1,2,3,4,5,6});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto grad=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{base,updates}));
    check(grad[0].view(),{2,3},{1,2,3,4,5,6});
    check(grad[1].view(),{2,3},{3,1,3,6,4,6});

    p.selected_indices={};
    auto same=take(graph.operation(GraphOp::scatter_add,std::array{base,empty},p));
    auto ef=take(graph.execute(bindings,std::array{same}));
    check(ef[0].view(),{2,3},{1,2,3,4,5,6});
    auto eg=take(differentiate_seeded(graph,bindings,same,seed.view(),std::array{base,empty}));
    check(eg[0].view(),{2,3},{1,2,3,4,5,6});
    check(eg[1].view(),{2,0},{});

    // Actual Graph delegates duplicate addition to the native owning kernel.
    Graph precise;
    auto pb=take(precise.input(DType::f32,{2,1}));
    auto pu=take(precise.input(DType::f32,{2,2}));
    p.axis=1;p.selected_indices={0,0};
    auto po=take(precise.operation(GraphOp::scatter_add,std::array{pb,pu},p));
    const float max=std::numeric_limits<float>::max();
    auto pv=tensor_test::make({2,1},{max,max});
    auto uv=tensor_test::make({2,2},{1,-max,2,-max});
    const std::array pbind{InputBinding{pb,pv.view()},InputBinding{pu,uv.view()}};
    auto pp=take(precise.execute(pbind,std::array{po}));
    check(pp[0].view(),{2,1},{1,2});
    auto ps=tensor_test::make({2,1},{3,4});
    auto pg=take(differentiate_seeded(precise,pbind,po,ps.view(),std::array{pb,pu}));
    check(pg[0].view(),{2,1},{3,4});check(pg[1].view(),{2,2},{3,3,4,4});
    Graph shared;
    auto x=take(shared.input(DType::f32,{2,2}));
    p.selected_indices={1,1};
    auto y=take(shared.operation(GraphOp::scatter_add,std::array{x,x},p));
    auto xv=tensor_test::make({2,2},{1,2,3,4});
    auto xs=tensor_test::make({2,2},{1,2,3,4});
    const std::array sb{InputBinding{x,xv.view()}};
    auto sg=take(differentiate_seeded(shared,sb,y,xs.view(),std::array{x}));
    check(sg[0].view(),{2,2},{3,4,7,8});
}
