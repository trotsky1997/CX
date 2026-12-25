// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/rope.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,2,2,3})),rank=take(graph.input(DType::f32,{2,2,3})),bad=take(graph.input(DType::u8,{2,2,2,3}));
    auto before=graph.nodes().size();
    REQUIRE(!graph.multihead_rope(999,2));REQUIRE(!graph.multihead_rope(rank,2));REQUIRE(!graph.multihead_rope(bad,2));
    REQUIRE(!graph.multihead_rope(x,3));REQUIRE(!graph.multihead_rope(x,4));REQUIRE(!graph.multihead_rope(x,2,0,0));
    REQUIRE(!graph.multihead_rope(x,2,std::numeric_limits<std::size_t>::max()));
    REQUIRE(graph.nodes().size()==before);
    auto rotated=take(graph.multihead_rope(x,2,1)),identity=take(graph.multihead_rope(x,0));
    REQUIRE(graph.nodes()[rotated].shape==Shape({2,2,2,3}));
    auto xv=tensor_test::make({2,2,2,3},{1,0,8,0,1,9,2,0,10,0,2,11,3,0,12,0,3,13,4,0,14,0,4,15});
    auto rv=take(Tensor::allocate(DType::f32,{2,2,3})),bv=take(Tensor::allocate(DType::u8,{2,2,2,3}));
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{rank,rv.view()},InputBinding{bad,bv.view()}};
    auto outputs=take(graph.execute(bindings,std::array{rotated,identity}));
    auto flat=take(reshape(xv.layout(),{4,2,3}));
    auto native=take(rope(TensorView{flat,xv.view().storage},2,1,10000.0));
    for(std::size_t i=0;i<24;++i) {
        REQUIRE(at(outputs[0].view(),i)==at(native.view(),i));
        REQUIRE(at(outputs[1].view(),i)==at(xv.view(),i));
        if(i%3==2)REQUIRE(at(outputs[0].view(),i)==at(xv.view(),i));
    }
    const float c1=std::cos(1.),s1=std::sin(1.),c2=std::cos(2.),s2=std::sin(2.);
    for(std::size_t plane=0;plane<4;++plane) {
        const float amplitude=static_cast<float>(plane+1);
        REQUIRE(std::abs(at(outputs[0].view(),plane*6)-amplitude*c1)<1e-6);
        REQUIRE(std::abs(at(outputs[0].view(),plane*6+1)-amplitude*s1)<1e-6);
        REQUIRE(std::abs(at(outputs[0].view(),plane*6+3)+amplitude*s2)<1e-6);
        REQUIRE(std::abs(at(outputs[0].view(),plane*6+4)-amplitude*c2)<1e-6);
    }
    auto seed=tensor_test::make({2,2,2,3},{1,2,3,4,5,6,7,8,9,10,11,12,-1,-2,-3,-4,-5,-6,-7,-8,-9,-10,-11,-12});
    auto grad=take(differentiate_seeded(graph,bindings,rotated,seed.view(),std::array{x}));
    auto flat_seed=take(reshape(seed.layout(),{4,2,3}));
    auto expected=take(rope_backward(TensorView{flat_seed,seed.view().storage},2,1,10000.0));
    for(std::size_t i=0;i<24;++i)REQUIRE(at(grad[0].view(),i)==at(expected.view(),i));
    auto idgrad=take(differentiate_seeded(graph,bindings,identity,seed.view(),std::array{x}));
    for(std::size_t i=0;i<24;++i)REQUIRE(at(idgrad[0].view(),i)==at(seed.view(),i));
    Graph attention;
    auto q=take(attention.input(DType::f32,{1,2,2,2})),k=take(attention.input(DType::f32,{1,1,2,2})),v=take(attention.input(DType::f32,{1,1,2,1}));
    auto qr=take(attention.multihead_rope(q,2)),kr=take(attention.multihead_rope(k,2));
    auto y=take(attention.operation(GraphOp::multihead_attention,std::array{qr,kr,v}));
    auto qv=tensor_test::make({1,2,2,2},{.2,.4,.1,-.3,-.2,.7,.3,.8}),kv=tensor_test::make({1,1,2,2},{.4,-.3,.2,.5}),vv=tensor_test::make({1,1,2,1},{3,7});
    const std::array ab{InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()}};
    auto as=tensor_test::make({1,2,2,1},{.4,-.7,.8,-.3});
    auto ag=take(differentiate_seeded(attention,ab,y,as.view(),std::array{q,k,v}));
    std::array<Tensor*,3> tensors{&qv,&kv,&vv};
    auto objective=[&](){auto out=take(attention.execute(ab,std::array{y}));double s=0;for(std::size_t i=0;i<4;++i)s+=static_cast<double>(at(out[0].view(),i))*at(as.view(),i);return s;};
    for(std::size_t n=0;n<3;++n)for(std::size_t i=0;i<take(elements(tensors[n]->shape()));++i) {
        auto view=tensors[n]->view();const auto ix=index_from_linear(view.shape(),i);float old=at(view,i),step=.001f;
        REQUIRE(write_f32(view,ix,old+step));auto hi=objective();REQUIRE(write_f32(view,ix,old-step));auto lo=objective();REQUIRE(write_f32(view,ix,old));
        REQUIRE(std::abs(at(ag[n].view(),i)-(hi-lo)/(2*step))<.0005);
    }
    Graph empty;auto e=take(empty.input(DType::f32,{2,0,3,2}));auto eo=take(empty.multihead_rope(e,2));auto ev=take(Tensor::allocate(DType::f32,{2,0,3,2}));
    auto er=take(empty.execute(std::array{InputBinding{e,ev.view()}},std::array{eo}));REQUIRE(er[0].shape()==Shape({2,0,3,2}));
    Graph limited(3);auto l=take(limited.input(DType::f32,{1,1,2,2}));REQUIRE(!limited.multihead_rope(l,2) && limited.nodes().size()==1);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(graph,bindings,rotated,seed.view(),std::array{x},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
