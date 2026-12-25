// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/gated_transformer_block.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,2,2})),q=take(g.input(DType::f32,{2,2})),k=take(g.input(DType::f32,{2,1})),
         v=take(g.input(DType::f32,{2,1})),o=take(g.input(DType::f32,{2,2})),an=take(g.input(DType::f32,{2})),
         fn=take(g.input(DType::f32,{2})),gate=take(g.input(DType::f32,{2,2})),up=take(g.input(DType::f32,{2,2})),
         down=take(g.input(DType::f32,{2,2})),m=take(g.input(DType::f32,{2,2}));
    GraphGatedTransformerWeights weights{{q,k,v,o},an,fn,gate,up,down};
    GraphGatedTransformerOptions opts;opts.query_heads=2;opts.depth=1;opts.epsilon=.1f;opts.additive_mask=m;
    auto before=g.nodes().size();auto invalid=weights;invalid.attention_norm=q;REQUIRE(!g.gated_transformer_block(x,invalid,opts));
    invalid=weights;invalid.feed_forward_norm=999;REQUIRE(!g.gated_transformer_block(x,invalid,opts));
    invalid=weights;invalid.down=k;REQUIRE(!g.gated_transformer_block(x,invalid,opts));
    auto wrongopts=opts;wrongopts.activation=static_cast<GatedFeedForwardOp>(99);REQUIRE(!g.gated_transformer_block(x,weights,wrongopts));
    wrongopts=opts;wrongopts.epsilon=0;REQUIRE(!g.gated_transformer_block(x,weights,wrongopts));REQUIRE(g.nodes().size()==before);
    auto sw=take(g.gated_transformer_block(x,weights,opts));opts.activation=GatedFeedForwardOp::geglu;
    auto ge=take(g.gated_transformer_block(x,weights,opts));
    auto tied=weights;tied.feed_forward_norm=an;auto tied_node=take(g.gated_transformer_block(x,tied,opts));
    auto xv=tensor_test::make({1,2,2},{.3,-.4,.7,.2}),qv=tensor_test::make({2,2},{.4,.2,-.3,.6}),kv=tensor_test::make({2,1},{.5,-.2}),
        vv=tensor_test::make({2,1},{.8,.4}),ov=tensor_test::make({2,2},{.3,-.5,.7,.1}),av=tensor_test::make({2},{1.1,-.7}),fv=tensor_test::make({2},{.8,1.3}),
        gv=tensor_test::make({2,2},{.5,-.2,.4,.6}),uv=tensor_test::make({2,2},{.3,.7,-.4,.1}),dv=tensor_test::make({2,2},{.1,.7,-.2,.4}),mv=tensor_test::make({2,2},{0,.2,-.1,.3});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},InputBinding{o,ov.view()},
        InputBinding{an,av.view()},InputBinding{fn,fv.view()},InputBinding{gate,gv.view()},InputBinding{up,uv.view()},InputBinding{down,dv.view()},InputBinding{m,mv.view()}};
    auto seed=tensor_test::make({1,2,2},{.4,-.7,.8,-.3});
    const std::array targets{x,q,k,v,o,an,fn,gate,up,down,m};
    std::array<Tensor*,11> tensors{&xv,&qv,&kv,&vv,&ov,&av,&fv,&gv,&uv,&dv,&mv};
    for(auto node:{sw,ge,tied_node}) {
        GatedTransformerOptions native;native.query_heads=2;native.depth=1;native.epsilon=.1f;native.additive_mask=mv.view();
        native.operation=node==sw?GatedFeedForwardOp::swiglu:GatedFeedForwardOp::geglu;
        const GatedTransformerWeights nw{{qv.view(),kv.view(),vv.view(),ov.view()},av.view(),node==tied_node?av.view():fv.view(),{gv.view(),uv.view(),dv.view()}};
        auto expected=take(gated_transformer_block(xv.view(),nw,native));auto out=take(g.execute(bindings,std::array{node}));
        for(std::size_t i=0;i<4;++i)REQUIRE(std::abs(at(out[0].view(),i)-at(expected.view(),i))<1e-6);
        auto grad=take(differentiate_seeded(g,bindings,node,seed.view(),targets));
        auto objective=[&](){auto r=take(g.execute(bindings,std::array{node}));double sum=0;for(std::size_t i=0;i<4;++i)sum+=static_cast<double>(at(r[0].view(),i))*at(seed.view(),i);return sum;};
        for(std::size_t a=0;a<tensors.size();++a) {
            auto view=tensors[a]->view();REQUIRE(grad[a].shape()==view.shape());
            for(std::size_t i=0;i<take(elements(view.shape()));++i) {
                auto idx=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
                REQUIRE(write_f32(view,idx,old+step));auto hi=objective();REQUIRE(write_f32(view,idx,old-step));auto lo=objective();REQUIRE(write_f32(view,idx,old));
                REQUIRE(std::abs(at(grad[a].view(),i)-(hi-lo)/(2*step))<.0005);
            }
        }
    }
    Graph limited(26);
    auto lx=take(limited.input(DType::f32,{1,2,2})),lq=take(limited.input(DType::f32,{2,2})),lk=take(limited.input(DType::f32,{2,1})),lv=take(limited.input(DType::f32,{2,1})),lo=take(limited.input(DType::f32,{2,2})),ln=take(limited.input(DType::f32,{2})),lf=take(limited.input(DType::f32,{2,2}));
    GraphGatedTransformerOptions limitopt;limitopt.query_heads=2;
    REQUIRE(!limited.gated_transformer_block(lx,{{lq,lk,lv,lo},ln,ln,lf,lf,lf},limitopt));
    REQUIRE(limited.nodes().size()==7);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(g,bindings,sw,seed.view(),targets,cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
