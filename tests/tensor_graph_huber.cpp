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
    for(auto e:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,2}));
    auto y=take(g.input(DType::f32,{2,2}));
    auto mismatched=take(g.input(DType::f32,{1,2}));
    auto u8=take(g.input(DType::u8,{2,2}));
    auto empty=take(g.input(DType::f32,{2,0}));
    auto before=g.nodes().size();
    GraphParameters p;p.huber_delta=2;
    auto bad=g.operation(GraphOp::mean_huber_loss,std::array{x,mismatched},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    bad=g.operation(GraphOp::mean_huber_loss,std::array{x,u8},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::mean_huber_loss,std::array{empty,empty},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_shape);
    REQUIRE(!g.operation(GraphOp::mean_huber_loss,std::array{x},p));
    for(float d:{0.0f,-1.0f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        GraphParameters invalid;invalid.huber_delta=d;
        bad=g.operation(GraphOp::mean_huber_loss,std::array{x,y},invalid);
        REQUIRE(!bad && bad.error().code==ErrorCode::invalid_data);
    }
    REQUIRE(g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::mean_huber_loss,std::array{x,y},p));
    auto same=take(g.operation(GraphOp::mean_huber_loss,std::array{x,x},p));
    auto xv=tensor_test::make({2,2},{0.5,2,-3,5});
    auto yv=tensor_test::make({2,2},{0,0,0,0});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{y,yv.view()}};
    auto v=take(g.execute(bindings,std::array{loss,same}));
    check(v[0].view(),{},{3.53125});
    check(v[1].view(),{},{0});
    auto grad=take(differentiate(g,bindings,loss,std::array{x,y}));
    check(grad[0].view(),{2,2},{0.125,0.5,-0.5,0.5});
    check(grad[1].view(),{2,2},{-0.125,-0.5,0.5,-0.5});
    auto seed=tensor_test::make({}, {4});
    auto vg=take(differentiate_seeded(g,bindings,loss,seed.view(),std::array{x,y}));
    check(vg[0].view(),{2,2},{0.5,2,-2,2});
    check(vg[1].view(),{2,2},{-0.5,-2,2,-2});
    auto alias=take(differentiate_seeded(g,bindings,same,seed.view(),std::array{x}));
    check(alias[0].view(),{2,2},{0,0,0,0});
    REQUIRE(write_f32(xv.view(),Shape{0,0},std::numeric_limits<float>::infinity()));
    auto nonfinite=g.execute(bindings,std::array{loss});
    REQUIRE(!nonfinite && nonfinite.error().code==ErrorCode::invalid_data);
    auto invalid_gradient=differentiate(g,bindings,loss,std::array{x});
    REQUIRE(!invalid_gradient && invalid_gradient.error().code==ErrorCode::invalid_data);

    Graph scalars;
    auto a=take(scalars.input(DType::f32,{}));
    auto b=take(scalars.input(DType::f32,{}));
    auto l=take(scalars.operation(GraphOp::mean_huber_loss,std::array{a,b}));
    auto av=tensor_test::make({}, {1e20f});
    auto bv=tensor_test::make({}, {0});
    const std::array sb{InputBinding{a,av.view()},InputBinding{b,bv.view()}};
    auto sv=take(scalars.execute(sb,std::array{l}));
    check(sv[0].view(),{},{1e20f});
    auto sg=take(differentiate(scalars,sb,l,std::array{a,b}));
    check(sg[0].view(),{},{1});
    check(sg[1].view(),{},{-1});
}
