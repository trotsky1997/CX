// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/transformer_block.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,2,2})),q=take(g.input(DType::f32,{2,2})),k=take(g.input(DType::f32,{2,1})),
        v=take(g.input(DType::f32,{2,1})),o=take(g.input(DType::f32,{2,2})),up=take(g.input(DType::f32,{2,2})),
        down=take(g.input(DType::f32,{2,2})),mask=take(g.input(DType::f32,{2,2}));
    const GraphTransformerAttentionWeights w{q,k,v,o};
    GraphTransformerBlockOptions opts;opts.query_heads=2;opts.kv_heads=1;opts.depth=1;opts.epsilon=.1f;opts.additive_mask=mask;
    const auto before=g.nodes().size();
    REQUIRE(!g.transformer_block(999,w,opts));auto invalid=opts;invalid.query_heads=3;REQUIRE(!g.transformer_block(x,w,invalid));
    invalid=opts;invalid.epsilon=0;REQUIRE(!g.transformer_block(x,w,invalid));
    invalid=opts;
    invalid.additive_mask=999;REQUIRE(!g.transformer_block(x,w,invalid));
    invalid=opts;invalid.feed_forward=GraphTransformerFeedForward{up,k};REQUIRE(!g.transformer_block(x,w,invalid));
    invalid=opts;invalid.feed_forward=GraphTransformerFeedForward{up,down,ActivationOp::relu};REQUIRE(!g.transformer_block(x,w,invalid));
    REQUIRE(!g.transformer_block(x,{q,q,v,o},opts));REQUIRE(g.nodes().size()==before);
    auto plain=take(g.transformer_block(x,w,opts));
    opts.feed_forward=GraphTransformerFeedForward{up,down,ActivationOp::gelu};
    auto full=take(g.transformer_block(x,w,opts));
    auto xv=tensor_test::make({1,2,2},{.3,-.4,.7,.2}),qv=tensor_test::make({2,2},{.4,.2,-.3,.6}),kv=tensor_test::make({2,1},{.5,-.2}),
        vv=tensor_test::make({2,1},{.8,.4}),ov=tensor_test::make({2,2},{.3,-.5,.7,.1}),uv=tensor_test::make({2,2},{.5,.2,-.4,.6}),
        dv=tensor_test::make({2,2},{.1,.7,-.2,.4}),mv=tensor_test::make({2,2},{0,.2,-.1,.3});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},
        InputBinding{o,ov.view()},InputBinding{up,uv.view()},InputBinding{down,dv.view()},InputBinding{mask,mv.view()}};
    TransformerBlockOptions native;native.query_heads=2;native.kv_heads=1;native.depth=1;native.epsilon=.1f;native.additive_mask=mv.view();
    const TransformerAttentionWeights weights{qv.view(),kv.view(),vv.view(),ov.view()};
    auto expected_plain=take(transformer_block(xv.view(),weights,native));
    native.feed_forward=TransformerFeedForward{uv.view(),dv.view(),ActivationOp::gelu};
    auto expected_full=take(transformer_block(xv.view(),weights,native));
    auto result=take(g.execute(bindings,std::array{plain,full}));
    for(std::size_t i=0;i<4;++i){REQUIRE(std::abs(at(result[0].view(),i)-at(expected_plain.view(),i))<1e-6);REQUIRE(std::abs(at(result[1].view(),i)-at(expected_full.view(),i))<1e-6);}
    auto seed=tensor_test::make({1,2,2},{.4,-.7,.8,-.3});
    const std::array targets{x,q,k,v,o,up,down,mask};
    auto grad=take(differentiate_seeded(g,bindings,full,seed.view(),targets));
    auto objective=[&](){auto out=take(g.execute(bindings,std::array{full}));double sum=0;for(std::size_t i=0;i<4;++i)sum+=static_cast<double>(at(out[0].view(),i))*at(seed.view(),i);return sum;};
    std::array<Tensor*,8> tensors{&xv,&qv,&kv,&vv,&ov,&uv,&dv,&mv};
    for(std::size_t a=0;a<tensors.size();++a) {
        auto view=tensors[a]->view();REQUIRE(grad[a].shape()==view.shape());
        for(std::size_t i=0;i<take(elements(view.shape()));++i) {
            auto ix=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
            REQUIRE(write_f32(view,ix,old+step));auto hi=objective();REQUIRE(write_f32(view,ix,old-step));auto lo=objective();REQUIRE(write_f32(view,ix,old));
            REQUIRE(std::abs(at(grad[a].view(),i)-(hi-lo)/(2*step))<.0005);
        }
    }
    Graph limited(10);auto lx=take(limited.input(DType::f32,{1,2,2})),lq=take(limited.input(DType::f32,{2,2})),lk=take(limited.input(DType::f32,{2,1})),lv=take(limited.input(DType::f32,{2,1})),lo=take(limited.input(DType::f32,{2,2}));
    GraphTransformerBlockOptions small;small.query_heads=2;small.depth=1;
    REQUIRE(!limited.transformer_block(lx,{lq,lk,lv,lo},small));REQUIRE(limited.nodes().size()==5);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(g,bindings,full,seed.view(),targets,cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
