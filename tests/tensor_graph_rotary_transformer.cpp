// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/attention.hpp>
#include <cx/tensor/rope.hpp>
#include <cx/tensor/nn.hpp>
#include <cx/tensor/matmul.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,2,2})),q=take(g.input(DType::f32,{2,2})),k=take(g.input(DType::f32,{2,2})),
         v=take(g.input(DType::f32,{2,2})),o=take(g.input(DType::f32,{2,2})),an=take(g.input(DType::f32,{2})),
         fn=take(g.input(DType::f32,{2})),gate=take(g.input(DType::f32,{2,1})),up=take(g.input(DType::f32,{2,1})),down=take(g.input(DType::f32,{1,2}));
    const GraphTransformerAttentionWeights w{q,k,v,o};const GraphGatedTransformerWeights gw{w,an,fn,gate,up,down};
    GraphTransformerBlockOptions opts;opts.depth=2;opts.epsilon=.1f;opts.causal=false;
    GraphGatedTransformerOptions go;go.depth=2;go.epsilon=.1f;go.causal=false;
    auto before=g.nodes().size();
    auto bad=opts;bad.rotary=GraphTransformerRotaryOptions{3,0,10000};REQUIRE(!g.transformer_block(x,w,bad));
    bad.rotary=GraphTransformerRotaryOptions{2,0,0};REQUIRE(!g.transformer_block(x,w,bad));
    bad.rotary=GraphTransformerRotaryOptions{2,std::numeric_limits<std::size_t>::max(),10000};REQUIRE(!g.transformer_block(x,w,bad));
    auto badg=go;badg.rotary=GraphTransformerRotaryOptions{4,0,10000};REQUIRE(!g.gated_transformer_block(x,gw,badg));
    REQUIRE(g.nodes().size()==before);
    auto plain=take(g.transformer_block(x,w,opts));
    auto idopts=opts;idopts.rotary=GraphTransformerRotaryOptions{0,1,10000};
    auto identity=take(g.transformer_block(x,w,idopts));
    opts.rotary=GraphTransformerRotaryOptions{2,1,10000};go.rotary=opts.rotary;
    auto rotated=take(g.transformer_block(x,w,opts));auto gated=take(g.gated_transformer_block(x,gw,go));
    auto xv=tensor_test::make({1,2,2},{.3,-.4,.7,.2}),qv=tensor_test::make({2,2},{1,.2,-.3,.8}),kv=tensor_test::make({2,2},{.5,-.2,.4,.8}),
        vv=tensor_test::make({2,2},{.8,.4,.3,-.2}),ov=tensor_test::make({2,2},{.3,-.5,.7,.1}),av=tensor_test::make({2},{1.1,-.7}),fv=tensor_test::make({2},{.8,1.3}),
        gv=tensor_test::make({2,1},{.5,.4}),uv=tensor_test::make({2,1},{.3,-.4}),dv=tensor_test::make({1,2},{.1,.7});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},InputBinding{o,ov.view()},
        InputBinding{an,av.view()},InputBinding{fn,fv.view()},InputBinding{gate,gv.view()},InputBinding{up,uv.view()},InputBinding{down,dv.view()}};
    auto reference=[&](bool learned,bool apply_rotation) {
        auto norm=learned?take(rms_norm_affine(xv.view(),av.view(),2,.1f)):take(rms_norm(xv.view(),2,.1f));
        auto qp=take(matmul(norm.view(),qv.view())),kp=take(matmul(norm.view(),kv.view())),vp=take(matmul(norm.view(),vv.view()));
        if(apply_rotation){qp=take(rope(qp.view(),2,1,10000));kp=take(rope(kp.view(),2,1,10000));}
        auto context=take(scaled_dot_product_attention(qp.view(),kp.view(),vp.view()));
        auto projected=take(matmul(context.view(),ov.view()));auto residual=take(binary(BinaryOp::add,xv.view(),projected.view()));
        if(!learned)return residual;
        auto ff_norm=take(rms_norm_affine(residual.view(),fv.view(),2,.1f));
        auto ff=take(gated_feed_forward(ff_norm.view(),{gv.view(),uv.view(),dv.view()}));
        return take(binary(BinaryOp::add,residual.view(),ff.view()));
    };
    auto results=take(g.execute(bindings,std::array{plain,identity,rotated,gated}));
    auto rp=reference(false,false),rr=reference(false,true),rg=reference(true,true);
    bool changed=false;
    for(std::size_t i=0;i<4;++i){
        REQUIRE(std::abs(at(results[0].view(),i)-at(rp.view(),i))<1e-6);
        REQUIRE(at(results[0].view(),i)==at(results[1].view(),i));
        REQUIRE(std::abs(at(results[2].view(),i)-at(rr.view(),i))<1e-6);
        REQUIRE(std::abs(at(results[3].view(),i)-at(rg.view(),i))<1e-6);
        changed|=std::abs(at(results[2].view(),i)-at(results[0].view(),i))>1e-4;
    }
    REQUIRE(changed); // Explicit positions affect attention; not an identity shim.
    auto seed=tensor_test::make({1,2,2},{.4,-.7,.8,-.3});
    const std::array targets{x,q,k,v,o,an,fn,gate,up,down};
    std::array<Tensor*,10> tensors{&xv,&qv,&kv,&vv,&ov,&av,&fv,&gv,&uv,&dv};
    for(auto node:{rotated,gated}) {
        auto grads=take(differentiate_seeded(g,bindings,node,seed.view(),targets));
        auto objective=[&](){auto r=take(g.execute(bindings,std::array{node}));double sum=0;for(std::size_t i=0;i<4;++i)sum+=static_cast<double>(at(r[0].view(),i))*at(seed.view(),i);return sum;};
        for(std::size_t n=0;n<tensors.size();++n)for(std::size_t i=0;i<take(elements(tensors[n]->shape()));++i) {
            auto view=tensors[n]->view();auto ix=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
            REQUIRE(write_f32(view,ix,old+step));auto hi=objective();REQUIRE(write_f32(view,ix,old-step));auto lo=objective();REQUIRE(write_f32(view,ix,old));
            REQUIRE(std::abs(at(grads[n].view(),i)-(hi-lo)/(2*step))<.0005);
        }
    }
    Graph limited(20);auto lx=take(limited.input(DType::f32,{1,2,2})),lq=take(limited.input(DType::f32,{2,2}));
    REQUIRE(!limited.transformer_block(lx,{lq,lq,lq,lq},opts));REQUIRE(limited.nodes().size()==2);
}
