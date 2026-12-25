// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    const std::array<std::int64_t,4> a{1,0,2,3};const std::array<std::int64_t,2> b{0,1};
    const std::array<std::span<const std::int64_t>,2> rows{a,b};auto batch=make_training_batch(rows,{4,0,99});
    auto mask=take(training_batch_attention_mask(batch));REQUIRE(mask.shape()==Shape({2,1,3,3}) && mask.dtype()==DType::f32);
    const float inf=-std::numeric_limits<float>::infinity();
    const std::array<float,18> expected{0,inf,inf,0,0,inf,0,0,0,0,inf,inf,inf,inf,inf,inf,inf,inf};
    for(std::size_t i=0;i<18;++i)REQUIRE(at(mask.view(),i)==expected[i]);
    AttentionMaskOptions too_small;too_small.max_bytes=71;REQUIRE(!training_batch_attention_mask(batch,too_small));
    AttentionMaskOptions invalid;invalid.window=0;REQUIRE(!training_batch_attention_mask(batch,invalid));
    invalid.window=1;invalid.causal_offset=std::numeric_limits<std::size_t>::max();REQUIRE(!training_batch_attention_mask(batch,invalid));
    Graph graph;
    auto q=take(graph.input(DType::f32,{2,2,3,1})),k=take(graph.input(DType::f32,{2,1,3,1})),v=take(graph.input(DType::f32,{2,1,3,1})),
         bad=take(graph.input(DType::f32,{2,1,2,1})),bytes=take(graph.input(DType::u8,{2,1,3,1}));
    const auto before=graph.nodes().size();
    REQUIRE(!graph.training_batch_self_attention(999,k,v,batch));
    REQUIRE(!graph.training_batch_self_attention(q,bad,v,batch));
    REQUIRE(!graph.training_batch_self_attention(q,k,bytes,batch));
    REQUIRE(!graph.training_batch_self_attention(k,q,v,batch));
    batch.lengths[0]=4;REQUIRE(!graph.training_batch_self_attention(q,k,v,batch));batch.lengths[0]=3;
    REQUIRE(graph.nodes().size()==before);
    auto out=take(graph.training_batch_self_attention(q,k,v,batch));REQUIRE(graph.nodes().size()==before+2);
    AttentionMaskOptions window;window.causal=true;window.window=1;
    auto local=take(graph.training_batch_self_attention(q,k,v,batch,window));
    AttentionMaskOptions bidirectional;auto global=take(graph.training_batch_self_attention(q,k,v,batch,bidirectional));
    // Original TrainingBatch can change after masks have been captured.
    batch.lengths.assign(2,0);
    auto qv=take(Tensor::allocate(DType::f32,{2,2,3,1})),kv=take(Tensor::allocate(DType::f32,{2,1,3,1}));
    auto vv=tensor_test::make({2,1,3,1},{2,4,6,8,99,77});
    auto bv=take(Tensor::allocate(DType::f32,{2,1,2,1})),mv=take(Tensor::allocate(DType::u8,{2,1,3,1}));
    const std::array bindings{InputBinding{q,qv.view()},InputBinding{k,kv.view()},InputBinding{v,vv.view()},InputBinding{bad,bv.view()},InputBinding{bytes,mv.view()}};
    auto result=take(graph.execute(bindings,std::array{out,local,global}));
    const std::array<float,12> causal{2,3,4,2,3,4,8,0,0,8,0,0},windowed{2,4,6,2,4,6,8,0,0,8,0,0},
        full{4,4,4,4,4,4,8,0,0,8,0,0};
    for(std::size_t i=0;i<12;++i) {
        REQUIRE(at(result[0].view(),i)==causal[i]);REQUIRE(at(result[1].view(),i)==windowed[i]);REQUIRE(at(result[2].view(),i)==full[i]);
    }
    auto seed=tensor_test::make({2,2,3,1},{1,1,1,1,1,1,1,1,1,1,1,1});
    auto grads=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{q,k,v}));
    for(std::size_t n:{0,1})for(std::size_t i=0;i<take(elements(grads[n].shape()));++i)REQUIRE(at(grads[n].view(),i)==0);
    const std::array<float,6> dv{11.f/3,5.f/3,2.f/3,2,0,0};for(std::size_t i=0;i<6;++i)REQUIRE(std::abs(at(grads[2].view(),i)-dv[i])<1e-6);
    auto local_grad=take(differentiate_seeded(graph,bindings,local,seed.view(),std::array{v}));
    const std::array<float,6> local_dv{2,2,2,2,0,0};for(std::size_t i=0;i<6;++i)REQUIRE(at(local_grad[0].view(),i)==local_dv[i]);
    Graph limited(4);auto lq=take(limited.input(DType::f32,{2,2,3,1})),lk=take(limited.input(DType::f32,{2,1,3,1})),lv=take(limited.input(DType::f32,{2,1,3,1}));
    REQUIRE(!limited.training_batch_self_attention(lq,lk,lv,batch));REQUIRE(limited.nodes().size()==3);
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(graph,bindings,out,seed.view(),std::array{v},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
