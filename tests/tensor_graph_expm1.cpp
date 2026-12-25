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
    auto x=take(g.input(DType::f32,{10}));
    auto u=take(g.input(DType::u8,{10}));
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::expm1,std::array{x,u}));
    REQUIRE(!g.operation(GraphOp::expm1,std::array{u}));
    REQUIRE(g.nodes().size()==before);
    auto y=take(g.operation(GraphOp::expm1,std::array{x}));
    auto xv=tensor_test::make({10},{1e-8f,-1e-8f,-20,90,-inf,inf,nan,-0.0f,1000,1});
    auto uv=take(Tensor::allocate(DType::u8,{10}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{u,uv.view()}};
    auto r=take(g.execute(b,std::array{y}));
    auto out=r[0].view();
    REQUIRE(out.shape()==Shape({10}));
    REQUIRE(at(out,0)>0 && std::abs(at(out,0)-1e-8f)<1e-14f);
    REQUIRE(at(out,1)<0 && std::abs(at(out,1)+1e-8f)<1e-14f);
    REQUIRE(at(out,2)==-1 && at(out,3)==inf && at(out,4)==-1 && at(out,5)==inf && std::isnan(at(out,6)));
    REQUIRE(at(out,7)==0 && std::signbit(at(out,7)));
    REQUIRE(at(out,8)==inf && std::abs(at(out,9)-std::expm1(1.f))<1e-6f);
    auto seed=tensor_test::make({10},{2,3,2,1e-10f,5,6,7,8,0,-3});
    auto vg=take(differentiate_seeded(g,b,y,seed.view(),std::array{x}));
    auto v=vg[0].view();
    REQUIRE(at(v,0)==2 && at(v,1)==3);
    REQUIRE(at(v,2)>0 && std::abs(at(v,2)-2*std::exp(-20.0))<1e-14);
    const double expected=std::exp(90.0)*static_cast<double>(1e-10f);
    REQUIRE(std::isfinite(at(v,3)) && std::abs(at(v,3)/expected-1)<1e-6);
    REQUIRE(at(v,4)==0 && at(v,5)==inf && std::isnan(at(v,6)) && at(v,7)==8 && at(v,8)==0);
    REQUIRE(std::abs(at(v,9)+3*std::exp(1.f))<1e-6f);
    REQUIRE(!unary(UnaryOp::expm1,uv.view()));
    REQUIRE(!unary(static_cast<UnaryOp>(999),xv.view()));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,y,seed.view(),std::array{x},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,2}));
    auto ey=take(empty.operation(GraphOp::expm1,std::array{ex}));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array eb{InputBinding{ex,ev.view()}};
    auto er=take(empty.execute(eb,std::array{ey}));
    REQUIRE(er[0].shape()==Shape({0,2}));
    auto eg=take(differentiate_seeded(empty,eb,ey,ev.view(),std::array{ex}));
    REQUIRE(eg[0].shape()==Shape({0,2}));
    Graph scalar;
    auto sx=take(scalar.input(DType::f32,{}));
    auto sy=take(scalar.operation(GraphOp::expm1,std::array{sx}));
    auto sv=tensor_test::make({}, {-1e-8f});
    auto sseed=tensor_test::make({}, {2});
    const std::array sb{InputBinding{sx,sv.view()}};
    auto sr=take(scalar.execute(sb,std::array{sy}));
    REQUIRE(at(sr[0].view(),0)<0);
    auto sg=take(differentiate_seeded(scalar,sb,sy,sseed.view(),std::array{sx}));
    REQUIRE(at(sg[0].view(),0)==2);
}
