// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    const auto x=take(g.input(DType::f32,{2,3}));
    const auto y=take(g.input(DType::f32,{1,3}));
    const auto scalar=take(g.input(DType::f32,{}));
    const auto u8=take(g.input(DType::u8,{3}));
    const auto wrongshape=take(g.input(DType::f32,{3,2}));
    const auto before=g.nodes().size();
    GraphParameters p;p.axis=2;
    auto bad=g.operation(GraphOp::dot,std::array{x,y},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::dot,std::array{scalar,scalar});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::dot,std::array{x,u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::dot,std::array{x,wrongshape});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    REQUIRE(!g.operation(GraphOp::dot,std::array{x}) && g.nodes().size()==before);
    auto row=take(g.operation(GraphOp::dot,std::array{x,y}));
    p.axis=0;p.keep_dims=true;
    auto col=take(g.operation(GraphOp::dot,std::array{x,y},p));
    auto same=take(g.operation(GraphOp::dot,std::array{x,x}));
    REQUIRE(g.nodes()[row].shape==Shape({2}) && g.nodes()[row].parameters.axis==1);
    REQUIRE(g.nodes()[col].shape==Shape({1,3}));
    auto xv=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto yv=tensor_test::make({1,3},{2,3,4});
    std::array bindings{InputBinding{x,xv.view()},InputBinding{y,yv.view()}};
    auto out=take(g.execute(bindings,std::array{row,col,same}));
    check(out[0].view(),{2},{20,47});
    check(out[1].view(),{1,3},{10,21,36});
    check(out[2].view(),{2},{14,77});
    auto seed=tensor_test::make({2},{2,5});
    auto rg=take(differentiate_seeded(g,bindings,row,seed.view(),std::array{x,y}));
    check(rg[0].view(),{2,3},{4,6,8,10,15,20});
    check(rg[1].view(),{1,3},{22,29,36});
    auto cseed=tensor_test::make({1,3},{3,4,5});
    auto cg=take(differentiate_seeded(g,bindings,col,cseed.view(),std::array{x,y}));
    check(cg[0].view(),{2,3},{6,12,20,6,12,20});
    check(cg[1].view(),{1,3},{15,28,45});
    auto sg=take(differentiate_seeded(g,bindings,same,seed.view(),std::array{x}));
    check(sg[0].view(),{2,3},{4,8,12,40,50,60});

    Graph edge;
    auto a=take(edge.input(DType::f32,{3,1}));
    auto b=take(edge.input(DType::f32,{}));
    auto d=take(edge.operation(GraphOp::dot,std::array{a,b}));
    auto empty=take(edge.input(DType::f32,{2,0}));
    auto e=take(edge.operation(GraphOp::dot,std::array{empty,b}));
    auto u=take(edge.constant(tensor_test::make({3},{1e20f,-1e20f,2})));
    auto v=take(edge.constant(tensor_test::make({3},{1e20f,1e20f,3})));
    auto stable=take(edge.operation(GraphOp::dot,std::array{u,v}));
    auto av=tensor_test::make({3,1},{1e20f,-1e20f,3});
    auto bv=tensor_test::make({}, {1});
    auto ev=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array eb{InputBinding{a,av.view()},InputBinding{b,bv.view()},InputBinding{empty,ev.view()}};
    auto eo=take(edge.execute(eb,std::array{d,e,stable}));
    check(eo[0].view(),{3},{1e20f,-1e20f,3});
    check(eo[1].view(),{2},{0,0});
    check(eo[2].view(),{},{6});
    auto es=tensor_test::make({3},{1e20f,1e20f,1});
    auto eg=take(differentiate_seeded(edge,eb,d,es.view(),std::array{a,b}));
    check(eg[0].view(),{3,1},{1e20f,1e20f,1});
    check(eg[1].view(),{},{3});
    auto ee=tensor_test::make({2},{1,2});
    auto emptygrad=take(differentiate_seeded(edge,eb,e,ee.view(),std::array{empty,b}));
    check(emptygrad[0].view(),{2,0},{});
    check(emptygrad[1].view(),{},{0});
}
