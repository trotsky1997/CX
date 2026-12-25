// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    const std::array<std::int64_t,3> a{0,1,0};const std::array<std::int64_t,2>b{1,0};
    const std::array<std::span<const std::int64_t>,2> rows{a,b};auto batch=make_training_batch(rows,{2,0,99});
    Graph g;
    auto x=take(g.input(DType::f32,{2,2,2})),q=take(g.input(DType::f32,{2,2})),k=take(g.input(DType::f32,{2,2})),
         v=take(g.input(DType::f32,{2,2})),o=take(g.input(DType::f32,{2,2})),an=take(g.input(DType::f32,{2})),
         fn=take(g.input(DType::f32,{2})),gate=take(g.input(DType::f32,{2,1})),up=take(g.input(DType::f32,{2,1})),down=take(g.input(DType::f32,{1,2}));
    const GraphTransformerAttentionWeights w{q,k,v,o};const GraphGatedTransformerWeights gw{w,an,fn,gate,up,down};
    GraphTransformerBlockOptions opts;opts.depth=2;opts.epsilon=.1f;opts.rotary=GraphTransformerRotaryOptions{2,3,10000};
    GraphGatedTransformerOptions go;go.depth=2;go.epsilon=.1f;go.rotary=opts.rotary;
    auto before=g.nodes().size();auto wrong=opts;wrong.additive_mask=x;REQUIRE(!g.training_batch_transformer_block(x,w,batch,wrong));
    REQUIRE(!g.training_batch_transformer_block(999,w,batch,opts));
    REQUIRE(!g.training_batch_transformer_block(x,w,batch,opts,0));
    REQUIRE(!g.training_batch_transformer_block(x,w,batch,opts,{},31));
    REQUIRE(!g.training_batch_gated_transformer_block(x,{{q,k,v,o},an,fn,gate,up,k},batch,go)); // invalid down after mask.
    REQUIRE(g.nodes().size()==before);
    auto ordinary=take(g.training_batch_transformer_block(x,w,batch,opts));
    auto gated=take(g.training_batch_gated_transformer_block(x,gw,batch,go,1));
    auto loss1=take(g.training_batch_cross_entropy(ordinary,batch)),loss2=take(g.training_batch_cross_entropy(gated,batch));
    // Compare to explicit native Graph masks with the exact same visibility.
    auto plain_mask=take(g.constant(take(training_batch_attention_mask(batch))));
    AttentionMaskOptions local;local.causal=true;local.window=1;
    auto local_mask=take(g.constant(take(training_batch_attention_mask(batch,local))));
    opts.causal=false;opts.additive_mask=plain_mask;go.causal=false;go.additive_mask=local_mask;
    auto explicit1=take(g.transformer_block(x,w,opts));auto explicit2=take(g.gated_transformer_block(x,gw,go));
    // Snapshot remains independent even after caller changes metadata.
    batch.lengths.assign(2,0);batch.labels.assign(4,99);
    auto xv=tensor_test::make({2,2,2},{.3,-.4,.7,.2,.4,.8,7,-8}),qv=tensor_test::make({2,2},{1,.2,-.3,.8}),
        kv=tensor_test::make({2,2},{.5,-.2,.4,.8}),vv=tensor_test::make({2,2},{.8,.4,.3,-.2}),ov=tensor_test::make({2,2},{.3,-.5,.7,.1}),
        av=tensor_test::make({2},{1.1,-.7}),fv=tensor_test::make({2},{.8,1.3}),gv=tensor_test::make({2,1},{.5,.4}),uv=tensor_test::make({2,1},{.3,-.4}),dv=tensor_test::make({1,2},{.1,.7});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},InputBinding{o,ov.view()},
        InputBinding{an,av.view()},InputBinding{fn,fv.view()},InputBinding{gate,gv.view()},InputBinding{up,uv.view()},InputBinding{down,dv.view()}};
    auto result=take(g.execute(bindings,std::array{ordinary,gated,explicit1,explicit2,loss1,loss2}));
    for(std::size_t i=0;i<8;++i){REQUIRE(at(result[0].view(),i)==at(result[2].view(),i));REQUIRE(at(result[1].view(),i)==at(result[3].view(),i));}
    REQUIRE(at(result[0].view(),6)==7 && at(result[0].view(),7)==-8); // attention padded residual, not zero.
    const std::array targets{x,q,k,v,o,an,fn,gate,up,down};
    auto grad1=take(differentiate(g,bindings,loss1,targets)),grad2=take(differentiate(g,bindings,loss2,targets));
    for(auto* grads:{&grad1,&grad2}){REQUIRE(at((*grads)[0].view(),6)==0 && at((*grads)[0].view(),7)==0);}
    bool any=false;for(std::size_t i=0;i<6;++i)any|=std::abs(at(grad2[0].view(),i))>1e-5;REQUIRE(any);
    REQUIRE(write_f32(xv.view(),Shape{1,1,0},-99));REQUIRE(write_f32(xv.view(),Shape{1,1,1},123));
    auto changed=take(g.execute(bindings,std::array{ordinary,gated,loss1,loss2}));
    for(std::size_t i=0;i<6;++i){REQUIRE(at(result[0].view(),i)==at(changed[0].view(),i));REQUIRE(at(result[1].view(),i)==at(changed[1].view(),i));}
    REQUIRE(at(result[4].view(),0)==at(changed[2].view(),0) && at(result[5].view(),0)==at(changed[3].view(),0));
    auto changed_grad=take(differentiate(g,bindings,loss2,targets));
    for(std::size_t n=0;n<targets.size();++n)for(std::size_t i=0;i<take(elements(grad2[n].shape()));++i)
        REQUIRE(at(grad2[n].view(),i)==at(changed_grad[n].view(),i));
    Graph limited(7);auto lx=take(limited.input(DType::f32,{2,2,2})),lw=take(limited.input(DType::f32,{2,2}));
    GraphTransformerBlockOptions lo;lo.depth=2;
    REQUIRE(!limited.training_batch_transformer_block(lx,{lw,lw,lw,lw},batch,lo));REQUIRE(limited.nodes().size()==2);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate(g,bindings,loss2,targets,cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
