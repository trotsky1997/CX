// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,2,2}));
    auto gate=take(graph.input(DType::f32,{2,3}));
    auto up=take(graph.input(DType::f32,{2,3}));
    auto down=take(graph.input(DType::f32,{3,2}));
    auto wrong=take(graph.input(DType::f32,{2,2}));
    auto mask=take(graph.input(DType::u8,{2,3}));
    auto rank=take(graph.input(DType::f32,{2}));
    auto empty=take(graph.input(DType::f32,{0,2}));
    auto before=graph.nodes().size();
    REQUIRE(!graph.gated_feed_forward(x,gate,up,999));
    REQUIRE(!graph.gated_feed_forward(x,gate,mask,down));
    REQUIRE(!graph.gated_feed_forward(rank,gate,up,down));
    REQUIRE(!graph.gated_feed_forward(empty,gate,up,down));
    REQUIRE(!graph.gated_feed_forward(x,gate,wrong,down));
    REQUIRE(!graph.gated_feed_forward(x,gate,up,wrong));
    REQUIRE(!graph.gated_feed_forward(x,gate,up,down,static_cast<GatedFeedForwardOp>(99)));
    REQUIRE(graph.nodes().size()==before);
    auto sw=take(graph.gated_feed_forward(x,gate,up,down));
    REQUIRE(graph.nodes().size()==before+5);
    auto ge=take(graph.gated_feed_forward(x,gate,up,down,GatedFeedForwardOp::geglu));
    auto tied=take(graph.gated_feed_forward(x,gate,gate,down));
    auto xv=tensor_test::make({2,2,2},{.3,-.2,.8,.4,-.7,.6,.5,-.1});
    auto gv=tensor_test::make({2,3},{.7,-.4,.3,-.5,.9,.2});
    auto uv=tensor_test::make({2,3},{.8,.2,-.6,.4,-.7,.5});
    auto dv=tensor_test::make({3,2},{.3,-.5,.6,.2,-.8,.1});
    auto wv=take(Tensor::allocate(DType::f32,{2,2}));
    auto mv=take(Tensor::allocate(DType::u8,{2,3}));
    auto rv=take(Tensor::allocate(DType::f32,{2}));
    auto ev=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{gate,gv.view()},InputBinding{up,uv.view()},InputBinding{down,dv.view()},
        InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()},InputBinding{rank,rv.view()},InputBinding{empty,ev.view()}};
    auto seed=tensor_test::make({2,2,2},{.4,-.3,.8,1.1,-.2,.6,-1.3,.9});
    const std::array targets{x,gate,up,down};
    std::array<Tensor*,4> values{&xv,&gv,&uv,&dv};
    for(auto n:{sw,ge,tied}) {
        GatedFeedForwardOptions opts;opts.operation=n==ge?GatedFeedForwardOp::geglu:GatedFeedForwardOp::swiglu;
        auto expected=take(gated_feed_forward(xv.view(),{gv.view(),n==tied?gv.view():uv.view(),dv.view()},opts));
        auto out=take(graph.execute(bindings,std::array{n}));
        REQUIRE(out[0].shape()==Shape({2,2,2}));
        for(std::size_t k=0;k<8;++k)REQUIRE(std::abs(at(expected.view(),k)-at(out[0].view(),k))<1e-6f);
        auto grad=take(differentiate_seeded(graph,bindings,n,seed.view(),targets));
        auto objective=[&](){auto result=take(graph.execute(bindings,std::array{n}));double sum=0;for(std::size_t i=0;i<8;++i) sum+=static_cast<double>(at(result[0].view(),i))*at(seed.view(),i);return sum;};
        for(std::size_t a=0;a<values.size();++a) {
            auto v=values[a]->view();REQUIRE(grad[a].shape()==v.shape());
            for(std::size_t k=0;k<take(elements(v.shape()));++k) {
                auto idx=index_from_linear(v.shape(),k);float old=at(v,k),step=.001f;
                REQUIRE(write_f32(v,idx,old+step));auto hi=objective();
                REQUIRE(write_f32(v,idx,old-step));auto lo=objective();
                REQUIRE(write_f32(v,idx,old));
                REQUIRE(std::abs(at(grad[a].view(),k)-(hi-lo)/(2*step))<.0003);
            }
        }
    }
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(graph,bindings,sw,seed.view(),targets,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph limited(8);
    auto lx=take(limited.input(DType::f32,{2,2})),lg=take(limited.input(DType::f32,{2,3})),
         lu=take(limited.input(DType::f32,{2,3})),ld=take(limited.input(DType::f32,{3,2}));
    REQUIRE(!limited.gated_feed_forward(lx,lg,lu,ld));
    REQUIRE(limited.nodes().size()==4);
    auto next=take(limited.operation(GraphOp::matmul,std::array{lx,lg}));
    REQUIRE(next==4);
}
