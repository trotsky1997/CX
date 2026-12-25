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
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::abs,std::array{x,u}));
    REQUIRE(!g.operation(GraphOp::abs,std::array{u}));
    REQUIRE(g.nodes().size()==before);
    auto y=take(g.operation(GraphOp::abs,std::array{x}));
    auto xv=tensor_test::make({8},{-3,2,-0.0f,0.0f,-inf,inf,nan,-1});
    auto uv=take(Tensor::allocate(DType::u8,{8}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{u,uv.view()}};
    auto r=take(g.execute(b,std::array{y}));
    const auto out=r[0].view();
    REQUIRE(out.shape()==Shape({8}) && at(out,0)==3 && at(out,1)==2);
    REQUIRE(at(out,2)==0 && !std::signbit(at(out,2)));
    REQUIRE(at(out,3)==0 && !std::signbit(at(out,3)));
    REQUIRE(at(out,4)==inf && at(out,5)==inf && std::isnan(at(out,6)) && at(out,7)==1);
    auto seed=tensor_test::make({8},{2,-3,inf,nan,4,-5,0,7});
    auto vg=take(differentiate_seeded(g,b,y,seed.view(),std::array{x}));
    auto v=vg[0].view();
    REQUIRE(at(v,0)==-2 && at(v,1)==-3);
    REQUIRE(at(v,2)==0 && at(v,3)==0);
    REQUIRE(at(v,4)==-4 && at(v,5)==-5 && std::isnan(at(v,6)) && at(v,7)==-7);
    auto invalid=unary(static_cast<UnaryOp>(999),xv.view());
    REQUIRE(!invalid && invalid.error().code==ErrorCode::unsupported);
    REQUIRE(!unary(UnaryOp::abs,uv.view()));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(g,b,y,seed.view(),std::array{x},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,2}));
    auto ey=take(empty.operation(GraphOp::abs,std::array{ex}));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array eb{InputBinding{ex,ev.view()}};
    auto er=take(empty.execute(eb,std::array{ey}));
    REQUIRE(er[0].shape()==Shape({0,2}));
    auto eg=take(differentiate_seeded(empty,eb,ey,ev.view(),std::array{ex}));
    REQUIRE(eg[0].shape()==Shape({0,2}));
    Graph scalar;
    auto sx=take(scalar.input(DType::f32,{}));
    auto sy=take(scalar.operation(GraphOp::abs,std::array{sx}));
    auto sv=tensor_test::make({}, {-4});
    auto sseed=tensor_test::make({}, {3});
    const std::array sb{InputBinding{sx,sv.view()}};
    auto sr=take(scalar.execute(sb,std::array{sy}));
    REQUIRE(sr[0].shape()==Shape{} && at(sr[0].view(),0)==4);
    auto sg=take(differentiate_seeded(scalar,sb,sy,sseed.view(),std::array{sx}));
    REQUIRE(at(sg[0].view(),0)==-3);
}
