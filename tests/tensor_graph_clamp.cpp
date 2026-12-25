// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t k) {return take(read_f32(v,index_from_linear(v.shape(),k)));}
int main() {
    const float inf=std::numeric_limits<float>::infinity();
    const float nan=std::numeric_limits<float>::quiet_NaN();
    Graph g;
    auto x=take(g.input(DType::f32,{8}));
    auto u=take(g.input(DType::u8,{8}));
    GraphParameters p;p.clamp_min=-1;p.clamp_max=2;
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::clamp,std::array{x,u},p));
    REQUIRE(!g.operation(GraphOp::clamp,std::array{u},p));
    REQUIRE(!g.operation(GraphOp::clamp,std::array{x}));
    auto invalid=p;invalid.clamp_min=3;
    REQUIRE(!g.operation(GraphOp::clamp,std::array{x},invalid));
    invalid=p;invalid.clamp_max=inf;
    REQUIRE(!g.operation(GraphOp::clamp,std::array{x},invalid));
    invalid=p;invalid.clamp_min=nan;
    REQUIRE(!g.operation(GraphOp::clamp,std::array{x},invalid));
    REQUIRE(g.nodes().size()==before);
    auto y=take(g.operation(GraphOp::clamp,std::array{x},p));
    auto equal=p;equal.clamp_min=equal.clamp_max=0;
    auto same=take(g.operation(GraphOp::clamp,std::array{x},equal));
    auto xv=tensor_test::make({8},{-3,-1,0,2,3,-inf,inf,nan});
    auto uv=take(Tensor::allocate(DType::u8,{8}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{u,uv.view()}};
    auto r=take(g.execute(b,std::array{y,same}));
    auto out=r[0].view();
    REQUIRE(out.shape()==Shape({8}));
    const std::array expected{-1.f,-1.f,0.f,2.f,2.f,-1.f,2.f};
    for(std::size_t i=0;i<expected.size();++i) REQUIRE(at(out,i)==expected[i]);
    REQUIRE(std::isnan(at(out,7)));
    for(std::size_t i=0;i<7;++i) REQUIRE(at(r[1].view(),i)==0);
    REQUIRE(std::isnan(at(r[1].view(),7)));
    auto seed=tensor_test::make({8},{inf,2,-3,4,nan,5,6,0});
    auto vg=take(differentiate_seeded(g,b,y,seed.view(),std::array{x}));
    const std::array expected_grad{0.f,2.f,-3.f,4.f,0.f,0.f,0.f};
    for(std::size_t i=0;i<expected_grad.size();++i) REQUIRE(at(vg[0].view(),i)==expected_grad[i]);
    REQUIRE(std::isnan(at(vg[0].view(),7)));
    auto cg=take(differentiate_seeded(g,b,same,seed.view(),std::array{x}));
    for(std::size_t i=0;i<7;++i) REQUIRE(at(cg[0].view(),i)==0);
    REQUIRE(std::isnan(at(cg[0].view(),7)));
    REQUIRE(!clamp(xv.view(),2,-1));
    REQUIRE(!clamp(xv.view(),-inf,2));
    REQUIRE(!clamp(uv.view(),-1,2));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,y,seed.view(),std::array{x},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,2}));
    auto ey=take(empty.operation(GraphOp::clamp,std::array{ex},p));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array eb{InputBinding{ex,ev.view()}};
    auto er=take(empty.execute(eb,std::array{ey}));
    REQUIRE(er[0].shape()==Shape({0,2}));
    auto eg=take(differentiate_seeded(empty,eb,ey,ev.view(),std::array{ex}));
    REQUIRE(eg[0].shape()==Shape({0,2}));
    Graph scalar;
    auto sx=take(scalar.input(DType::f32,{}));
    auto sy=take(scalar.operation(GraphOp::clamp,std::array{sx},p));
    auto sv=tensor_test::make({}, {-4});
    auto sseed=tensor_test::make({}, {3});
    const std::array sb{InputBinding{sx,sv.view()}};
    auto sr=take(scalar.execute(sb,std::array{sy}));
    REQUIRE(sr[0].shape()==Shape{} && at(sr[0].view(),0)==-1);
    auto sg=take(differentiate_seeded(scalar,sb,sy,sseed.view(),std::array{sx}));
    REQUIRE(at(sg[0].view(),0)==0);
}
