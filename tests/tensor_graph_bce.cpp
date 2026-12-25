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
    for(float e:expected) REQUIRE(std::abs(take(read_f32(v,index_from_linear(shape,i++)))-e)<1e-6f);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2}));
    auto t=take(g.input(DType::f32,{2}));
    auto mismatch=take(g.input(DType::f32,{1}));
    auto u8=take(g.input(DType::u8,{2}));
    auto empty=take(g.input(DType::f32,{0}));
    const auto before=g.nodes().size();
    auto bad=g.operation(GraphOp::mean_bce_with_logits,std::array{x,mismatch});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    bad=g.operation(GraphOp::mean_bce_with_logits,std::array{x,u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::mean_bce_with_logits,std::array{empty,empty});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_shape);
    REQUIRE(!g.operation(GraphOp::mean_bce_with_logits,std::array{x}) && g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::mean_bce_with_logits,std::array{x,t}));
    auto xv=tensor_test::make({2},{2,-2});
    auto tv=tensor_test::make({2},{1,0});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{t,tv.view()}};
    auto v=take(g.execute(bindings,std::array{loss}));
    const float expected=std::log1p(std::exp(-2.0f));
    const float tail=std::exp(-2.0f)/(1+std::exp(-2.0f));
    check(v[0].view(),{},{expected});
    auto grad=take(differentiate(g,bindings,loss,std::array{x,t}));
    check(grad[0].view(),{2},{-tail/2,tail/2});
    check(grad[1].view(),{2},{-1,1});
    auto seed=tensor_test::make({}, {2});
    auto sg=take(differentiate_seeded(g,bindings,loss,seed.view(),std::array{x,t}));
    check(sg[0].view(),{2},{-tail,tail});
    check(sg[1].view(),{2},{-2,2});
    REQUIRE(write_f32(tv.view(),Shape{0},1.5f));
    auto invalid_target=g.execute(bindings,std::array{loss});
    REQUIRE(!invalid_target && invalid_target.error().code==ErrorCode::invalid_data);
    REQUIRE(write_f32(tv.view(),Shape{0},1.0f));
    REQUIRE(write_f32(xv.view(),Shape{0},std::numeric_limits<float>::infinity()));
    auto invalid_logits=differentiate(g,bindings,loss,std::array{x,t});
    REQUIRE(!invalid_logits && invalid_logits.error().code==ErrorCode::invalid_data);

    Graph extreme;
    auto a=take(extreme.input(DType::f32,{2}));
    auto b=take(extreme.input(DType::f32,{2}));
    auto l=take(extreme.operation(GraphOp::mean_bce_with_logits,std::array{a,b}));
    auto av=tensor_test::make({2},{100,-100});
    auto bv=tensor_test::make({2},{1,0});
    const std::array eb{InputBinding{a,av.view()},InputBinding{b,bv.view()}};
    auto ev=take(extreme.execute(eb,std::array{l}));
    auto value=take(read_f32(ev[0].view(),Shape{}));
    REQUIRE(value>0 && value<1e-42f);
    auto eg=take(differentiate(extreme,eb,l,std::array{a,b}));
    REQUIRE(take(read_f32(eg[0].view(),Shape{0}))<0);
    REQUIRE(take(read_f32(eg[0].view(),Shape{1}))>0);
    check(eg[1].view(),{2},{-50,50});

    Graph alias;
    auto z=take(alias.constant(tensor_test::make({}, {0})));
    auto same=take(alias.operation(GraphOp::mean_bce_with_logits,std::array{z,z}));
    auto aliasv=take(alias.execute({},std::array{same}));
    check(aliasv[0].view(),{},{std::log(2.0f)});
    auto aliasg=take(differentiate(alias,{},same,std::array{z}));
    check(aliasg[0].view(),{},{0.5f});
}
