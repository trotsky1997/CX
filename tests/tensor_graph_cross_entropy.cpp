// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/cross_entropy_backward.hpp>
#include <array>
#include <iostream>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { if (!r) std::cerr<<r.error().message<<"\n"; REQUIRE(r); return std::move(*r); }
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph graph;auto x=take(graph.input(DType::f32,{3,3}));
    auto bad_rank=take(graph.input(DType::f32,{3}));
    auto mask=take(graph.input(DType::u8,{3,3}));
    auto noclass=take(graph.input(DType::f32,{3,0}));
    GraphParameters p;p.cross_entropy_labels={1,99,0};p.ignored_class_id=99;
    auto before=graph.nodes().size();
    REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x,bad_rank},p));
    REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{bad_rank},p));
    REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{mask},p));
    REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{noclass},p));
    auto invalid=p;invalid.cross_entropy_labels.pop_back();REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x},invalid));
    invalid=p;invalid.cross_entropy_labels[0]=3;REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x},invalid));
    invalid=p;invalid.axis=1;REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x},invalid));
    invalid=p;invalid.keep_dims=true;REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x},invalid));
    invalid=p;invalid.label_smoothing=.1f;REQUIRE(!graph.operation(GraphOp::cross_entropy,std::array{x},invalid));
    REQUIRE(graph.nodes().size()==before);
    auto loss=take(graph.operation(GraphOp::cross_entropy,std::array{x},p));
    auto twice=take(graph.operation(GraphOp::add,std::array{loss,loss}));
    p.cross_entropy_labels[0]=99;p.cross_entropy_labels[2]=99;
    auto strict=take(graph.operation(GraphOp::cross_entropy,std::array{x},p));
    p.class_empty_zero=true;
    auto zero=take(graph.operation(GraphOp::cross_entropy,std::array{x},p));
    auto xv=tensor_test::make({3,3},{0,0,0,2,1,-3,100,-100,-100});
    auto rv=take(Tensor::allocate(DType::f32,{3}));
    auto mv=take(Tensor::allocate(DType::u8,{3,3}));
    auto nv=take(Tensor::allocate(DType::f32,{3,0}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{bad_rank,rv.view()},InputBinding{mask,mv.view()},InputBinding{noclass,nv.view()}};
    auto out=take(graph.execute(b,std::array{loss}));
    REQUIRE(out[0].shape().empty());
    REQUIRE(std::abs(at(out[0].view(),0)-std::log(3.)/2)<1e-6);
    auto seed=tensor_test::make({}, {-3});
    auto grad=take(differentiate_seeded(graph,b,loss,seed.view(),std::array{x}));
    CrossEntropyOptions opts;opts.ignored_id=99;
    auto native=take(cross_entropy_backward(xv.view(),std::array<std::size_t,3>{1,99,0},-3,opts));
    const std::array<float,9> expected{-.5f,1,-.5f,0,0,0,0,0,0};
    for(std::size_t k=0;k<9;++k){REQUIRE(std::abs(at(grad[0].view(),k)-expected[k])<1e-6);REQUIRE(at(grad[0].view(),k)==at(native.view(),k));}
    auto accumulated=take(differentiate_seeded(graph,b,twice,seed.view(),std::array{x}));
    for(std::size_t k=0;k<9;++k)REQUIRE(std::abs(at(accumulated[0].view(),k)-2*expected[k])<1e-6);
    REQUIRE(!graph.execute(b,std::array{strict}));
    auto z=take(graph.execute(b,std::array{zero}));REQUIRE(at(z[0].view(),0)==0);
    auto zg=take(differentiate_seeded(graph,b,zero,seed.view(),std::array{x}));
    for(std::size_t k=0;k<9;++k)REQUIRE(at(zg[0].view(),k)==0);
    auto inf=std::numeric_limits<float>::infinity();
    auto nonfinite=tensor_test::make({}, {inf});
    auto ng=differentiate_seeded(graph,b,loss,nonfinite.view(),std::array{x});REQUIRE(!ng && ng.error().code==ErrorCode::invalid_data);
    REQUIRE(write_f32(xv.view(),Shape{1,0},inf));REQUIRE(!graph.execute(b,std::array{loss})); // even ignored rows must be finite.
    REQUIRE(write_f32(xv.view(),Shape{1,0},2));
    const float max=std::numeric_limits<float>::max();
    REQUIRE(write_f32(xv.view(),Shape{0,0},max));REQUIRE(write_f32(xv.view(),Shape{0,1},-max));
    REQUIRE(write_f32(xv.view(),Shape{2,0},-max));REQUIRE(write_f32(xv.view(),Shape{2,1},max));
    auto overflow=graph.execute(b,std::array{loss});REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow);
    // Instrument the actual reverse-mode edge: the tiny non-target probability
    // rounds to zero unseeded but remains nonzero after the real large seed.
    Graph extreme;auto input=take(extreme.input(DType::f32,{1,2}));
    GraphParameters ep;ep.cross_entropy_labels={0};
    auto el=take(extreme.operation(GraphOp::cross_entropy,std::array{input},ep));
    auto e=tensor_test::make({1,2},{0,-110});
    const std::array eb{InputBinding{input,e.view()}};
    auto huge=tensor_test::make({}, {1e38f});
    auto eg=take(differentiate_seeded(extreme,eb,el,huge.view(),std::array{input}));
    const double expect=std::exp(-110.)*1e38f;
    REQUIRE(at(eg[0].view(),0)<0 && at(eg[0].view(),1)>0);
    REQUIRE(at(eg[0].view(),0)==-at(eg[0].view(),1));
    REQUIRE(std::abs(at(eg[0].view(),1)/expect-1)<1e-6);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=differentiate_seeded(graph,b,loss,seed.view(),std::array{x},cancel.get_token());REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
