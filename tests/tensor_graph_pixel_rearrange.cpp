// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{1,4,1,2}));
    auto wrong=take(g.input(DType::f32,{1,3,1,2}));
    auto wrong_rank=take(g.input(DType::f32,{4}));
    auto mask=take(g.input(DType::u8,{1,4,1,2}));
    GraphParameters p;p.pixel_scale=2;
    const auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{wrong},p));
    REQUIRE(!g.operation(GraphOp::pixel_unshuffle,std::array{x},p));
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{wrong_rank},p));
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{mask},p));
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{x,wrong},p));
    GraphParameters invalid;invalid.pixel_scale=0;
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{x},invalid));
    invalid.pixel_scale=std::numeric_limits<std::size_t>::max();
    REQUIRE(!g.operation(GraphOp::pixel_shuffle,std::array{x},invalid));
    REQUIRE(g.nodes().size()==before);
    auto shuffled=take(g.operation(GraphOp::pixel_shuffle,std::array{x},p));
    auto original=take(g.operation(GraphOp::pixel_unshuffle,std::array{shuffled},p));
    REQUIRE(g.nodes()[shuffled].shape==Shape({1,1,2,4}));
    REQUIRE(g.nodes()[original].shape==Shape({1,4,1,2}));
    auto xv=tensor_test::make({1,4,1,2},{1,2,3,4,5,6,7,8});
    auto wv=tensor_test::make({1,3,1,2},{0,0,0,0,0,0});
    auto rv=tensor_test::make({4},{0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{1,4,1,2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{wrong,wv.view()},InputBinding{wrong_rank,rv.view()},InputBinding{mask,mv.view()}};
    auto r=take(g.execute(b,std::array{shuffled,original}));
    check(r[0].view(),{1,1,2,4},{1,3,2,4,5,7,6,8});
    check(r[1].view(),{1,4,1,2},{1,2,3,4,5,6,7,8});
    auto seed=tensor_test::make({1,1,2,4},{10,20,30,40,50,60,70,80});
    auto v=take(differentiate_seeded(g,b,shuffled,seed.view(),std::array{x}));
    check(v[0].view(),{1,4,1,2},{10,30,20,40,50,70,60,80});
    auto seeded=tensor_test::make({1,4,1,2},{10,20,30,40,50,60,70,80});
    auto inv=take(differentiate_seeded(g,b,original,seeded.view(),std::array{x,shuffled}));
    check(inv[0].view(),{1,4,1,2},{10,20,30,40,50,60,70,80});
    check(inv[1].view(),{1,1,2,4},{10,30,20,40,50,70,60,80});
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{shuffled},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph empty;
    auto e=take(empty.input(DType::f32,{0,4,1,2}));
    auto es=take(empty.operation(GraphOp::pixel_shuffle,std::array{e},p));
    auto ev=take(Tensor::allocate(DType::f32,{0,4,1,2}));
    auto sv=take(Tensor::allocate(DType::f32,{0,1,2,4}));
    const std::array eb{InputBinding{e,ev.view()}};
    auto er=take(empty.execute(eb,std::array{es}));
    check(er[0].view(),{0,1,2,4},{});
    auto eg=take(differentiate_seeded(empty,eb,es,sv.view(),std::array{e}));
    check(eg[0].view(),{0,4,1,2},{});
}
