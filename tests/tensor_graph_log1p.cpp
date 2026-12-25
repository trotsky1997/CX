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
    auto x=take(g.input(DType::f32,{9}));
    auto u=take(g.input(DType::u8,{9}));
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::log1p,std::array{x,u}));
    REQUIRE(!g.operation(GraphOp::log1p,std::array{u}));
    REQUIRE(g.nodes().size()==before);
    auto y=take(g.operation(GraphOp::log1p,std::array{x}));
    auto xv=tensor_test::make({9},{1e-8f,-1e-8f,-.5f,-1,-2,inf,nan,-0.0f,3});
    auto uv=take(Tensor::allocate(DType::u8,{9}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{u,uv.view()}};
    auto r=take(g.execute(b,std::array{y}));
    auto out=r[0].view();
    REQUIRE(out.shape()==Shape({9}));
    REQUIRE(at(out,0)>0 && std::abs(at(out,0)-1e-8f)<1e-14f);
    REQUIRE(at(out,1)<0 && std::abs(at(out,1)+1e-8f)<1e-14f);
    REQUIRE(std::abs(at(out,2)-std::log(.5f))<1e-6f);
    REQUIRE(at(out,3)==-inf && std::isnan(at(out,4)) && at(out,5)==inf && std::isnan(at(out,6)));
    REQUIRE(at(out,7)==0 && std::signbit(at(out,7)));
    REQUIRE(std::abs(at(out,8)-std::log(4.f))<1e-6f);
    auto seed=tensor_test::make({9},{2,3,4,5,6,7,8,9,10});
    auto vg=take(differentiate_seeded(g,b,y,seed.view(),std::array{x}));
    auto v=vg[0].view();
    REQUIRE(at(v,0)==2 && at(v,1)==3 && at(v,2)==8 && at(v,3)==inf);
    REQUIRE(std::isnan(at(v,4)) && at(v,5)==0 && std::isnan(at(v,6)) && at(v,7)==9 && at(v,8)==2.5);
    REQUIRE(!unary(UnaryOp::log1p,uv.view()));
    REQUIRE(!unary(static_cast<UnaryOp>(999),xv.view()));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,y,seed.view(),std::array{x},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,2}));
    auto ey=take(empty.operation(GraphOp::log1p,std::array{ex}));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array eb{InputBinding{ex,ev.view()}};
    auto er=take(empty.execute(eb,std::array{ey}));
    REQUIRE(er[0].shape()==Shape({0,2}));
    auto eg=take(differentiate_seeded(empty,eb,ey,ev.view(),std::array{ex}));
    REQUIRE(eg[0].shape()==Shape({0,2}));
    Graph scalar;
    auto sx=take(scalar.input(DType::f32,{}));
    auto sy=take(scalar.operation(GraphOp::log1p,std::array{sx}));
    auto sv=tensor_test::make({}, {std::nextafter(-1.0f,0.0f)});
    auto sseed=tensor_test::make({}, {2});
    const std::array sb{InputBinding{sx,sv.view()}};
    auto sr=take(scalar.execute(sb,std::array{sy}));
    REQUIRE(at(sr[0].view(),0)==std::log1p(std::nextafter(-1.0f,0.0f)));
    auto sg=take(differentiate_seeded(scalar,sb,sy,sseed.view(),std::array{sx}));
    REQUIRE(at(sg[0].view(),0)==33554432.f);
}
