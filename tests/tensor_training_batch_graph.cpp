// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <array>
#include <cmath>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    const std::array<std::int64_t,4> row1{1,0,2,3};
    const std::array<std::int64_t,2> row2{3,1};
    const std::array<std::span<const std::int64_t>,3> rows{row1,row2,std::span<const std::int64_t>()};
    auto batch=make_training_batch(rows,{4,0,99});
    auto mask=take(training_batch_supervision_mask(batch));REQUIRE(mask.dtype()==DType::u8 && mask.shape()==Shape({3,3}));
    const std::array<unsigned,9> expected{1,1,1,1,0,0,0,0,0};
    for(std::size_t i=0;i<9;++i)REQUIRE(std::to_integer<unsigned>(mask.view().storage[i])==expected[i]);
    REQUIRE(!training_batch_supervision_mask(batch,8));
    Graph graph;
    auto logits=take(graph.input(DType::f32,{3,3,4})),bad=take(graph.input(DType::f32,{3,2,4})),bytes=take(graph.input(DType::u8,{3,3,4}));
    const auto before=graph.nodes().size();
    REQUIRE(!graph.training_batch_cross_entropy(999,batch));
    REQUIRE(!graph.training_batch_cross_entropy(bad,batch));
    REQUIRE(!graph.training_batch_cross_entropy(bytes,batch));
    batch.labels[0]=42;REQUIRE(!graph.training_batch_cross_entropy(logits,batch));batch.labels[0]=0;
    batch.lengths[0]=4;REQUIRE(!graph.training_batch_cross_entropy(logits,batch));batch.lengths[0]=3;
    batch.labels.pop_back();REQUIRE(!graph.training_batch_cross_entropy(logits,batch));batch.labels.push_back(99);
    REQUIRE(graph.nodes().size()==before);
    CrossEntropyOptions opts;opts.ignored_id=2;
    auto loss=take(graph.training_batch_cross_entropy(logits,batch,opts));
    REQUIRE(graph.nodes().size()==before+2);
    auto lv=take(Tensor::allocate(DType::f32,{3,3,4})),bv=take(Tensor::allocate(DType::f32,{3,2,4})),uv=take(Tensor::allocate(DType::u8,{3,3,4}));
    const std::array bindings{InputBinding{logits,lv.view()},InputBinding{bad,bv.view()},InputBinding{bytes,uv.view()}};
    auto native=take(masked_sequence_cross_entropy(lv.view(),batch,opts));REQUIRE(native.supervised_positions==3);
    // Mutating caller-owned batch after graph construction cannot affect snapshot.
    batch.labels.assign(batch.labels.size(),99);batch.lengths.assign(batch.lengths.size(),0);
    auto output=take(graph.execute(bindings,std::array{loss}));REQUIRE(std::abs(at(output[0].view(),0)-native.value)<1e-6);
    auto seed=tensor_test::make({}, {-2});
    auto grad=take(differentiate_seeded(graph,bindings,loss,seed.view(),std::array{logits}));
    for(std::size_t i=0;i<36;++i)REQUIRE(std::abs(at(grad[0].view(),i)+2*at(native.gradient.view(),i))<1e-6);
    REQUIRE(at(grad[0].view(),0)>.49); // actual token ID zero is supervised, not padding.
    for(std::size_t i=4;i<8;++i)REQUIRE(at(grad[0].view(),i)==0); // explicit ignore ID.
    for(std::size_t i=16;i<36;++i)REQUIRE(at(grad[0].view(),i)==0); // padding.
    Graph limited(2);auto l=take(limited.input(DType::f32,{3,3,4}));
    REQUIRE(!limited.training_batch_cross_entropy(l,batch));REQUIRE(limited.nodes().size()==1);
    auto strict=take(graph.training_batch_cross_entropy(logits,batch));REQUIRE(!graph.execute(bindings,std::array{strict}));
    opts.empty_policy=EmptyLossPolicy::zero;
    auto zero=take(graph.training_batch_cross_entropy(logits,batch,opts));auto z=take(graph.execute(bindings,std::array{zero}));REQUIRE(at(z[0].view(),0)==0);
    auto zg=take(differentiate_seeded(graph,bindings,zero,seed.view(),std::array{logits}));for(std::size_t i=0;i<36;++i)REQUIRE(at(zg[0].view(),i)==0);
    auto empty=make_training_batch({}, {4,0,99});auto em=take(training_batch_supervision_mask(empty));REQUIRE(em.shape()==Shape({0,0}));
    std::stop_source cancel;cancel.request_stop();auto stopped=differentiate_seeded(graph,bindings,loss,seed.view(),std::array{logits},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
