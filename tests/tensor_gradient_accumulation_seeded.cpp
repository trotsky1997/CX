// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/gradient_accumulation.hpp>
#include <array>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && take(elements(shape))==expected.size());
    std::size_t i=0;for(float e:expected)REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,2}));
    auto w=take(graph.input(DType::f32,{2,1}));
    auto output=take(graph.operation(GraphOp::matmul,std::array{x,w}));
    auto scalar=take(graph.operation(GraphOp::sum,std::array{output}));
    auto xv=tensor_test::make({2,2},{1,2,3,4});
    auto yv=tensor_test::make({2,2},{2,0,-1,1});
    auto wv=tensor_test::make({2,1},{2,-1});
    auto s1=tensor_test::make({2,1},{1,2});
    auto s2=tensor_test::make({2,1},{-1,3});
    const std::array b1{InputBinding{x,xv.view()},InputBinding{w,wv.view()}};
    const std::array b2{InputBinding{x,yv.view()},InputBinding{w,wv.view()}};
    const std::array targets{w,x};
    GradientAccumulator acc;
    REQUIRE(acc.accumulate_graph_seeded(graph,b1,output,s1.view(),targets));
    REQUIRE(acc.microbatches()==1);
    auto first=take(acc.mean());check(first[0].view(),{2,1},{7,10});check(first[1].view(),{2,2},{2,-1,4,-2});
    REQUIRE(acc.accumulate_graph_seeded(graph,b2,output,s2.view(),targets));
    REQUIRE(acc.microbatches()==2);
    auto mean=take(acc.mean());check(mean[0].view(),{2,1},{1,6.5});check(mean[1].view(),{2,2},{0,0,5,-2.5});
    auto badshape=tensor_test::make({2},{1,1});
    auto mask=take(Tensor::allocate(DType::u8,{2,1}));
    REQUIRE(!acc.accumulate_graph_seeded(graph,b1,output,badshape.view(),targets));
    REQUIRE(!acc.accumulate_graph_seeded(graph,b1,output,mask.view(),targets));
    REQUIRE(!acc.accumulate_graph_seeded(graph,b1,output,s1.view(),std::array{w}));
    REQUIRE(!acc.accumulate_graph_seeded(graph,b1,output,s1.view(),std::array{w,w})); // second shape mismatch, no first update.
    REQUIRE(!acc.accumulate_graph_seeded(graph,b1,999,s1.view(),targets));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=acc.accumulate_graph_seeded(graph,b1,output,s1.view(),targets,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(acc.microbatches()==2);
    auto unchanged=take(acc.mean());check(unchanged[0].view(),{2,1},{1,6.5});check(unchanged[1].view(),{2,2},{0,0,5,-2.5});
    // Returned means are owning; a later scalar accumulation is compatible.
    REQUIRE(write_f32(mean[0].view(),Shape{0,0},999));
    REQUIRE(acc.accumulate_graph(graph,b1,scalar,targets));
    REQUIRE(acc.microbatches()==3);
    auto combined=take(acc.mean());check(combined[0].view(),{2,1},{2,19.f/3});check(combined[1].view(),{2,2},{2.f/3,-1.f/3,4,-2});
    check(first[0].view(),{2,1},{7,10});
    acc.clear();REQUIRE(acc.microbatches()==0 && !acc.mean());
    REQUIRE(acc.accumulate_graph_seeded(graph,b2,output,s2.view(),targets));
    check(take(acc.mean())[0].view(),{2,1},{-5,3});
}
