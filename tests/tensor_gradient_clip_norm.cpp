// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/gradient_clip_value.hpp>
#include <cx/tensor/gradient_accumulation.hpp>
#include <cx/tensor/optimizer.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && take(elements(shape))==expected.size());
    std::size_t i=0;for(float e:expected)REQUIRE(at(v,i++)==e);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2})),w=take(graph.input(DType::f32,{2}));
    auto y=take(graph.operation(GraphOp::mul,std::array{x,w}));
    auto loss=take(graph.operation(GraphOp::sum,std::array{y}));
    auto xv=tensor_test::make({2},{3,0}),wv=tensor_test::make({2},{0,4});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{w,wv.view()}};
    WeightedGradientAccumulator acc;
    REQUIRE(acc.accumulate_graph(graph,bindings,loss,std::array{w,x},5));
    auto gradients=take(acc.mean());const std::array<TensorView,2> views{gradients[0].view(),gradients[1].view()};
    auto clipped=take(clip_grad_norm(views,2.5));
    REQUIRE(clipped.total_norm==5 && clipped.scale==.5);
    check(clipped.gradients[0].view(),{2},{1.5,0});check(clipped.gradients[1].view(),{2},{0,2});
    check(gradients[0].view(),{2},{3,0});check(gradients[1].view(),{2},{0,4});
    auto updated=take(sgd(wv.view(),clipped.gradients[0].view(),.5f));check(updated.view(),{2},{-.75,4});
    auto unclip=take(clip_grad_norm(views,5));REQUIRE(unclip.total_norm==5 && unclip.scale==1);
    REQUIRE(write_f32(unclip.gradients[0].view(),Shape{0},99));check(gradients[0].view(),{2},{3,0});
    auto zero=take(clip_grad_norm(views,0));REQUIRE(zero.scale==0 && zero.total_norm==5);check(zero.gradients[1].view(),{2},{0,0});
    auto scalar=tensor_test::make({}, {-3});
    auto strided_source=tensor_test::make({2,2},{4,99,0,99});
    auto strided=static_cast<TensorView>(strided_source.view());strided.layout=take(slice(strided.layout,1,0,1));
    auto empty=take(Tensor::allocate(DType::f32,{0,2}));
    auto strided_result=take(clip_grad_norm(std::array<TensorView,3>{scalar.view(),strided,empty.view()},2.5));
    REQUIRE(strided_result.total_norm==5 && strided_result.scale==.5);
    check(strided_result.gradients[0].view(),{}, {-1.5});
    check(strided_result.gradients[1].view(),{2,1},{2,0});
    check(strided_result.gradients[2].view(),{0,2},{});
    auto none=take(clip_grad_norm({},0));REQUIRE(none.total_norm==0 && none.scale==1 && none.gradients.empty());
    auto zeros=tensor_test::make({2},{0,0});auto zz=take(clip_grad_norm(std::array<TensorView,1>{zeros.view()},0));
    REQUIRE(zz.total_norm==0 && zz.scale==1);
    const float max=std::numeric_limits<float>::max(),tiny=std::numeric_limits<float>::denorm_min();
    auto huge=tensor_test::make({2},{max,-max}),small=tensor_test::make({1},{tiny});
    auto huge_result=take(clip_grad_norm(std::array<TensorView,1>{huge.view()},1));
    REQUIRE(std::isfinite(huge_result.total_norm) && huge_result.total_norm>max && huge_result.scale>0);
    REQUIRE(std::abs(at(huge_result.gradients[0].view(),0)-1/std::sqrt(2.))<1e-6);
    REQUIRE(std::abs(at(huge_result.gradients[0].view(),1)+1/std::sqrt(2.))<1e-6);
    auto small_result=take(clip_grad_norm(std::array<TensorView,1>{small.view()},static_cast<double>(tiny)));
    REQUIRE(small_result.total_norm==tiny && small_result.scale==1 && at(small_result.gradients[0].view(),0)==tiny);
    for(float special:{std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        auto invalid=tensor_test::make({1},{special});REQUIRE(!clip_grad_norm(std::array<TensorView,1>{invalid.view()},1));REQUIRE(!clip_grad_norm(views,special));
    }
    auto mask=take(Tensor::allocate(DType::u8,{2}));REQUIRE(!clip_grad_norm(std::array<TensorView,1>{mask.view()},1));
    REQUIRE(!clip_grad_norm(views,-1));
    auto bad=strided;bad.layout.offset=bad.storage.size();REQUIRE(!clip_grad_norm(std::array<TensorView,1>{bad},1));
    std::stop_source cancel;cancel.request_stop();auto stopped=clip_grad_norm(views,1,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
