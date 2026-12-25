// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) {
        auto x=take(read_f32(v,index_from_linear(shape,i++)));
        if(std::isnan(e)) REQUIRE(std::isnan(x));
        else REQUIRE(x==e);
    }
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,2}));
    auto y=take(g.input(DType::f32,{1,2}));
    auto scalar=take(g.input(DType::f32,{}));
    auto mismatch=take(g.input(DType::f32,{3}));
    auto u8=take(g.input(DType::u8,{2}));
    const auto before=g.nodes().size();
    GraphParameters p;p.axis=2;
    auto bad=g.operation(GraphOp::l2_distance,std::array{x,y},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::l2_distance,std::array{scalar,scalar});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::l2_distance,std::array{x,u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::l2_distance,std::array{x,mismatch});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    REQUIRE(!g.operation(GraphOp::l2_distance,std::array{x}) && g.nodes().size()==before);
    auto rows=take(g.operation(GraphOp::l2_distance,std::array{x,y}));
    p.axis=0;p.keep_dims=true;
    auto cols=take(g.operation(GraphOp::l2_distance,std::array{x,y},p));
    auto alias=take(g.operation(GraphOp::l2_distance,std::array{x,x}));
    auto xv=tensor_test::make({2,2},{3,4,0,0});
    auto yv=tensor_test::make({1,2},{0,0});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{y,yv.view()}};
    auto f=take(g.execute(bindings,std::array{rows,cols,alias}));
    check(f[0].view(),{2},{5,0});
    check(f[1].view(),{1,2},{3,4});
    check(f[2].view(),{2},{0,0});
    auto rs=tensor_test::make({2},{5,10});
    auto rg=take(differentiate_seeded(g,bindings,rows,rs.view(),std::array{x,y}));
    check(rg[0].view(),{2,2},{3,4,0,0});
    check(rg[1].view(),{1,2},{-3,-4});
    auto cs=tensor_test::make({1,2},{2,3});
    auto cg=take(differentiate_seeded(g,bindings,cols,cs.view(),std::array{x,y}));
    check(cg[0].view(),{2,2},{2,3,0,0});
    check(cg[1].view(),{1,2},{-2,-3});
    auto ag=take(differentiate_seeded(g,bindings,alias,rs.view(),std::array{x}));
    check(ag[0].view(),{2,2},{0,0,0,0});
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    REQUIRE(write_f32(xv.view(),Shape{0,0},nan));
    auto nv=take(g.execute(bindings,std::array{rows}));
    check(nv[0].view(),{2},{nan,0});
    auto ng=take(differentiate_seeded(g,bindings,rows,rs.view(),std::array{x,y}));
    check(ng[0].view(),{2,2},{nan,nan,0,0});
    check(ng[1].view(),{1,2},{nan,nan});

    Graph edges;
    auto a=take(edges.input(DType::f32,{3,1}));
    auto b=take(edges.input(DType::f32,{}));
    auto e=take(edges.input(DType::f32,{2,0}));
    auto distance=take(edges.operation(GraphOp::l2_distance,std::array{a,b}));
    auto empty=take(edges.operation(GraphOp::l2_distance,std::array{e,b}));
    auto av=tensor_test::make({3,1},{1e20f,-1e20f,3});
    auto bv=tensor_test::make({}, {0});
    auto ev=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array eb{InputBinding{a,av.view()},InputBinding{b,bv.view()},InputBinding{e,ev.view()}};
    auto r=take(edges.execute(eb,std::array{distance,empty}));
    check(r[0].view(),{3},{1e20f,1e20f,3});
    check(r[1].view(),{2},{0,0});
    auto seed=tensor_test::make({3},{1e20f,1e20f,3});
    auto eg=take(differentiate_seeded(edges,eb,distance,seed.view(),std::array{a,b}));
    check(eg[0].view(),{3,1},{1e20f,-1e20f,3});
    check(eg[1].view(),{},{-3});
    auto es=tensor_test::make({2},{1,2});
    auto emptyg=take(differentiate_seeded(edges,eb,empty,es.view(),std::array{e,b}));
    check(emptyg[0].view(),{2,0},{});
    check(emptyg[1].view(),{},{0});
}
