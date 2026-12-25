// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/gradient_accumulation.hpp>
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && take(elements(shape))==expected.size());
    std::size_t i=0;for(auto e:expected)REQUIRE(std::abs(at(v,i++)-e)<1e-6f);
}
int main() {
    // Two microbatches with different supervised counts. Each graph loss
    // already averages active labels, so weight by 1 and 3 before averaging.
    Graph g;auto x=take(g.input(DType::f32,{1,3,2})),mask=take(g.input(DType::u8,{1,3}));
    auto bias=take(g.input(DType::f32,{2}));
    auto logits=take(g.operation(GraphOp::add,std::array{x,bias}));
    GraphParameters p;p.sequence_labels={0,1,1};
    auto loss=take(g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,mask},p));
    auto xv=tensor_test::make({1,3,2},{0,0,0,0,0,0}),bv=tensor_test::make({2},{0,0});
    auto m1=take(Tensor::allocate(DType::u8,{1,3})),m3=take(Tensor::allocate(DType::u8,{1,3}));
    auto a=m1.view(),b=m3.view();a.storage[0]=std::byte{1};a.storage[1]=std::byte{0};a.storage[2]=std::byte{0};
    for(auto& e:b.storage)e=std::byte{1};
    const std::array b1{InputBinding{x,xv.view()},InputBinding{mask,m1.view()},InputBinding{bias,bv.view()}};
    const std::array b3{InputBinding{x,xv.view()},InputBinding{mask,m3.view()},InputBinding{bias,bv.view()}};
    auto loss1=take(masked_sequence_cross_entropy(xv.view(),p.sequence_labels,std::array<std::uint8_t,3>{1,0,0}));
    auto loss3=take(masked_sequence_cross_entropy(xv.view(),p.sequence_labels,std::array<std::uint8_t,3>{1,1,1}));
    REQUIRE(loss1.supervised_positions==1 && loss3.supervised_positions==3);
    WeightedGradientAccumulator acc;const std::array targets{bias,x};
    REQUIRE(acc.accumulate_graph(g,b1,loss,targets,loss1.supervised_positions));
    REQUIRE(acc.accumulate_graph(g,b3,loss,targets,loss3.supervised_positions));
    REQUIRE(acc.microbatches()==2 && acc.total_weight()==4);
    auto mean=take(acc.mean());
    check(mean[0].view(),{2},{0,0});check(mean[1].view(),{1,3,2},{-.25,.25,.125,-.125,.125,-.125});
    REQUIRE(!acc.accumulate_graph(g,b3,loss,targets,0));
    REQUIRE(!acc.accumulate_graph(g,b3,loss,std::array{bias,bias},1));
    REQUIRE(!acc.accumulate_graph(g,b3,loss,std::array{bias},1));
    auto invalid=tensor_test::make({1,3,2},{0,0,0,0,0,std::numeric_limits<float>::infinity()});
    REQUIRE(!acc.accumulate(std::array<TensorView,2>{bv.view(),invalid.view()},1));
    auto seed=tensor_test::make({}, {1});std::stop_source cancel;cancel.request_stop();
    auto stopped=acc.accumulate_graph_seeded(g,b3,loss,seed.view(),targets,2,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(acc.microbatches()==2 && acc.total_weight()==4);
    auto unchanged=take(acc.mean());check(unchanged[0].view(),{2},{0,0});check(unchanged[1].view(),{1,3,2},{-.25,.25,.125,-.125,.125,-.125});
    REQUIRE(acc.accumulate_graph_seeded(g,b1,loss,seed.view(),targets,4));
    auto updated=take(acc.mean());check(updated[0].view(),{2},{-.25,.25});
    REQUIRE(write_f32(mean[0].view(),Shape{0},123));check(take(acc.mean())[0].view(),{2},{-.25,.25});
    acc.clear();REQUIRE(!acc.mean() && acc.total_weight()==0 && acc.microbatches()==0);
    // Large weighted sums are accumulated in double, not overflowing F32.
    const float largest=std::numeric_limits<float>::max();
    auto big=tensor_test::make({1},{largest});
    auto neg=tensor_test::make({1},{-largest});
    REQUIRE(acc.accumulate(std::array<TensorView,1>{big.view()},2));
    REQUIRE(at(take(acc.mean())[0].view(),0)==largest);
    REQUIRE(acc.accumulate(std::array<TensorView,1>{neg.view()},2));
    REQUIRE(at(take(acc.mean())[0].view(),0)==0);
    acc.clear();
    REQUIRE(acc.accumulate(std::array<TensorView,1>{big.view()},std::numeric_limits<std::size_t>::max()));
    auto overflow=acc.accumulate(std::array<TensorView,1>{neg.view()},1);
    REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow && acc.microbatches()==1);
    REQUIRE(at(take(acc.mean())[0].view(),0)==largest);
}
