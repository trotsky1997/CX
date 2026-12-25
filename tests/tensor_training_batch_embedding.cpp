// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/optimizer.hpp>
#include <array>
#include <cmath>
#include <cstring>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    const std::array<std::int64_t,4> a{1,0,2,3};
    const std::array<std::int64_t,2> b{0,1};
    const std::array<std::span<const std::int64_t>,2> rows{a,b};
    auto batch=make_training_batch(rows,{4,0,99});
    const std::vector<std::int64_t> expected{1,0,2,0,0,0};
    REQUIRE(take(training_batch_token_indices(batch))==expected);
    REQUIRE(!training_batch_token_indices(batch,47));
    Graph g;
    auto table=take(g.input(DType::f32,{4,4})),small=take(g.input(DType::f32,{2,4})),
        rank=take(g.input(DType::f32,{4})),bad=take(g.input(DType::u8,{4,4}));
    auto before=g.nodes().size();
    REQUIRE(!g.training_batch_embedding(999,batch));
    REQUIRE(!g.training_batch_embedding(small,batch));
    REQUIRE(!g.training_batch_embedding(rank,batch));
    REQUIRE(!g.training_batch_embedding(bad,batch));
    const std::int64_t neg=-1,outside=99,original=1;
    std::memcpy(batch.input_ids.view().storage.data(),&neg,sizeof(neg));
    REQUIRE(!training_batch_token_indices(batch) && !g.training_batch_embedding(table,batch));
    std::memcpy(batch.input_ids.view().storage.data(),&outside,sizeof(outside));
    REQUIRE(!g.training_batch_embedding(table,batch));
    std::memcpy(batch.input_ids.view().storage.data(),&original,sizeof(original));
    batch.lengths[0]=4;REQUIRE(!g.training_batch_embedding(table,batch));batch.lengths[0]=3;
    REQUIRE(g.nodes().size()==before);
    auto embedded=take(g.training_batch_embedding(table,batch));REQUIRE(g.nodes()[embedded].shape==Shape({2,3,4}));
    auto loss=take(g.training_batch_cross_entropy(embedded,batch));
    // Overwrite the caller's original token after graph construction.
    std::memcpy(batch.input_ids.view().storage.data(),&outside,sizeof(outside));
    auto distinct=tensor_test::make({4,4},{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16});
    auto sv=take(Tensor::allocate(DType::f32,{2,4})),rv=take(Tensor::allocate(DType::f32,{4})),mv=take(Tensor::allocate(DType::u8,{4,4}));
    const std::array distinct_inputs{InputBinding{table,distinct.view()},InputBinding{small,sv.view()},InputBinding{rank,rv.view()},InputBinding{bad,mv.view()}};
    auto out=take(g.execute(distinct_inputs,std::array{embedded}));
    for(std::size_t i=0;i<expected.size();++i)for(std::size_t j=0;j<4;++j)
        REQUIRE(at(out[0].view(),i*4+j)==at(distinct.view(),static_cast<std::size_t>(expected[i])*4+j));
    auto zeros=take(Tensor::allocate(DType::f32,{4,4}));
    const std::array bindings{InputBinding{table,zeros.view()},InputBinding{small,sv.view()},InputBinding{rank,rv.view()},InputBinding{bad,mv.view()}};
    auto result=take(g.execute(bindings,std::array{loss}));REQUIRE(std::abs(at(result[0].view(),0)-std::log(4.))<1e-6);
    auto grad=take(differentiate(g,bindings,loss,std::array{table}));
    const std::array<float,16> exact{.125f,-.125f,-.125f,.125f,-.1875f,.0625f,.0625f,.0625f,.0625f,.0625f,.0625f,-.1875f,0,0,0,0};
    for(std::size_t i=0;i<16;++i)REQUIRE(at(grad[0].view(),i)==exact[i]);
    auto seed=tensor_test::make({}, {-2});auto vjp=take(differentiate_seeded(g,bindings,loss,seed.view(),std::array{table}));
    for(std::size_t i=0;i<16;++i)REQUIRE(at(vjp[0].view(),i)==-2*exact[i]);
    auto update=take(sgd(zeros.view(),grad[0].view(),.5f));
    for(std::size_t i=0;i<16;++i)REQUIRE(at(update.view(),i)==-.5f*exact[i]);
    auto empty=make_training_batch({}, {4,0,99});auto e=take(g.training_batch_embedding(table,empty));
    auto er=take(g.execute(bindings,std::array{e}));REQUIRE(er[0].shape()==Shape({0,0,4}));
    Graph limited(1);auto et=take(limited.input(DType::f32,{4,4}));
    REQUIRE(!limited.training_batch_embedding(et,empty) && limited.nodes().size()==1);
}
