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
    Graph g;auto x=take(g.input(DType::f32,{2,2,4})),bad=take(g.input(DType::u8,{2,2,4})),rank=take(g.input(DType::f32,{4}));
    auto before=g.nodes().size();
    REQUIRE(!g.split_attention_heads(x,0));REQUIRE(!g.split_attention_heads(x,3));REQUIRE(!g.split_attention_heads(999,2));
    REQUIRE(!g.split_attention_heads(rank,2));REQUIRE(!g.split_attention_heads(bad,2));REQUIRE(!g.merge_attention_heads(x));REQUIRE(!g.merge_attention_heads(999));
    REQUIRE(g.nodes().size()==before);
    auto split=take(g.split_attention_heads(x,2));auto merged=take(g.merge_attention_heads(split));
    auto xv=tensor_test::make({2,2,4},{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16});
    auto bv=take(Tensor::allocate(DType::u8,{2,2,4})),rv=take(Tensor::allocate(DType::f32,{4}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{bad,bv.view()},InputBinding{rank,rv.view()}};
    auto result=take(g.execute(b,std::array{split,merged}));
    REQUIRE(result[0].shape()==Shape({2,2,2,2}) && result[1].shape()==Shape({2,2,4}));
    const std::array<float,16> expected{1,2,5,6,3,4,7,8,9,10,13,14,11,12,15,16};
    for(std::size_t i=0;i<16;++i){REQUIRE(at(result[0].view(),i)==expected[i]);REQUIRE(at(result[1].view(),i)==at(xv.view(),i));}
    auto seed=tensor_test::make({2,2,2,2},{1,2,3,4,5,6,7,8,-1,-2,-3,-4,-5,-6,-7,-8});
    auto grad=take(differentiate_seeded(g,b,split,seed.view(),std::array{x}));
    const std::array<float,16> inverse{1,2,5,6,3,4,7,8,-1,-2,-5,-6,-3,-4,-7,-8};
    for(std::size_t i=0;i<16;++i)REQUIRE(at(grad[0].view(),i)==inverse[i]);
    auto round=take(differentiate_seeded(g,b,merged,xv.view(),std::array{x}));
    for(std::size_t i=0;i<16;++i)REQUIRE(at(round[0].view(),i)==at(xv.view(),i));
    // Actual transformer-style projected Q/K/V -> split -> GQA -> merge.
    Graph t;
    auto in=take(t.input(DType::f32,{1,2,2})),wq=take(t.input(DType::f32,{2,4})),wk=take(t.input(DType::f32,{2,2})),wv=take(t.input(DType::f32,{2,2}));
    auto qp=take(t.operation(GraphOp::matmul,std::array{in,wq})),kp=take(t.operation(GraphOp::matmul,std::array{in,wk})),vp=take(t.operation(GraphOp::matmul,std::array{in,wv}));
    auto q=take(t.split_attention_heads(qp,2)),k=take(t.split_attention_heads(kp,1)),v=take(t.split_attention_heads(vp,1));
    auto att=take(t.operation(GraphOp::multihead_attention,std::array{q,k,v}));
    auto y=take(t.merge_attention_heads(att));
    auto iv=tensor_test::make({1,2,2},{.2,-.4,.3,.7}),qv=tensor_test::make({2,4},{.4,.3,-.1,.6,.8,.1,.2,-.7}),
        kv=tensor_test::make({2,2},{.3,.2,-.4,.6}),vv=tensor_test::make({2,2},{.8,-.5,.2,.7});
    const std::array tb{InputBinding{in,iv.view()},InputBinding{wq,qv.view()},InputBinding{wk,kv.view()},InputBinding{wv,vv.view()}};
    auto ts=tensor_test::make({1,2,4},{1,.4,-.6,.7,-.3,.1,.8,-.4});
    auto tg=take(differentiate_seeded(t,tb,y,ts.view(),std::array{in,wq,wk,wv}));
    auto objective=[&](){auto o=take(t.execute(tb,std::array{y}));REQUIRE(o[0].shape()==Shape({1,2,4}));double sum=0;for(std::size_t i=0;i<8;++i)sum+=static_cast<double>(at(o[0].view(),i))*at(ts.view(),i);return sum;};
    std::array<Tensor*,4> operands{&iv,&qv,&kv,&vv};
    for(std::size_t n=0;n<4;++n)for(std::size_t i=0;i<take(elements(operands[n]->shape()));++i) {
        auto view=operands[n]->view();auto ix=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
        REQUIRE(write_f32(view,ix,old+step));auto hi=objective();REQUIRE(write_f32(view,ix,old-step));auto lo=objective();REQUIRE(write_f32(view,ix,old));
        REQUIRE(std::abs(at(tg[n].view(),i)-(hi-lo)/(2*step))<.0004);
    }
    Graph empty;auto e=take(empty.input(DType::f32,{2,0,4}));auto es=take(empty.split_attention_heads(e,2)),em=take(empty.merge_attention_heads(es));
    auto ev=take(Tensor::allocate(DType::f32,{2,0,4}));auto eo=take(empty.execute(std::array{InputBinding{e,ev.view()}},std::array{es,em}));
    REQUIRE(eo[0].shape()==Shape({2,2,0,2}) && eo[1].shape()==Shape({2,0,4}));
    Graph limited(2);auto l=take(limited.input(DType::f32,{1,2,4}));REQUIRE(!limited.split_attention_heads(l,2) && limited.nodes().size()==1);
    Graph limited_merge(2);auto lm=take(limited_merge.input(DType::f32,{1,2,2,2}));REQUIRE(!limited_merge.merge_attention_heads(lm) && limited_merge.nodes().size()==1);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(g,b,split,seed.view(),std::array{x},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
