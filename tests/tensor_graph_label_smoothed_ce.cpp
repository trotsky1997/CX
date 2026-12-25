// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(std::abs(take(read_f32(v,index_from_linear(shape,i++)))-e)<1e-5f);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,3,2}));
    auto scalar=take(g.input(DType::f32,{}));
    auto mask=take(g.input(DType::u8,{2,3,2}));
    GraphParameters p;p.axis=1;p.label_smoothing=.25f;
    p.class_targets={0,2,std::nullopt,99};p.ignored_class_id=99;
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x,scalar},p));
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{scalar},p));
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{mask},p));
    auto bad=p;bad.axis=3;
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},bad));
    bad=p;bad.class_targets.pop_back();
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},bad));
    bad=p;bad.class_targets[0]=3;
    REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},bad));
    for(float value:{-.1f,1.1f,std::numeric_limits<float>::infinity()}) {
        bad=p;bad.label_smoothing=value;
        REQUIRE(!g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},bad));
    }
    REQUIRE(g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},p));
    p.class_targets={std::nullopt,std::nullopt,99,99};
    auto strict=take(g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},p));
    p.class_empty_zero=true;
    auto zero=take(g.operation(GraphOp::label_smoothed_cross_entropy,std::array{x},p));
    auto xv=tensor_test::make({2,3,2},{0,0,0,0,0,0,0,0,0,0,0,0});
    auto sv=tensor_test::make({}, {0});
    auto mv=take(Tensor::allocate(DType::u8,{2,3,2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{scalar,sv.view()},InputBinding{mask,mv.view()}};
    auto r=take(g.execute(b,std::array{loss}));
    check(r[0].view(),{},{std::log(3.0f)});
    auto seed=tensor_test::make({}, {2});
    auto vg=take(differentiate_seeded(g,b,loss,seed.view(),std::array{x}));
    check(vg[0].view(),{2,3,2},{-.5,.25,.25,.25,.25,-.5,0,0,0,0,0,0});
    auto bad_empty=g.execute(b,std::array{strict});
    REQUIRE(!bad_empty && bad_empty.error().code==ErrorCode::invalid_shape);
    auto z=take(g.execute(b,std::array{zero}));
    check(z[0].view(),{},{0});
    auto zg=take(differentiate_seeded(g,b,zero,seed.view(),std::array{x}));
    check(zg[0].view(),{2,3,2},{0,0,0,0,0,0,0,0,0,0,0,0});
    auto infinity = tensor_test::make({}, {std::numeric_limits<float>::infinity()});
    auto infg=take(differentiate_seeded(g,b,loss,infinity.view(),std::array{x}));
    for(std::size_t k=6;k<12;++k)
        REQUIRE(take(read_f32(infg[0].view(),index_from_linear({2,3,2},k)))==0.0f);
    auto infzero=take(differentiate_seeded(g,b,zero,infinity.view(),std::array{x}));
    check(infzero[0].view(),{2,3,2},{0,0,0,0,0,0,0,0,0,0,0,0});

    REQUIRE(write_f32(xv.view(),Shape{1,0,0},std::numeric_limits<float>::infinity()));
    auto nonfinite=g.execute(b,std::array{loss});
    REQUIRE(!nonfinite && nonfinite.error().code==ErrorCode::invalid_data);
    REQUIRE(write_f32(xv.view(),Shape{1,0,0},0));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{loss},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph extreme;
    auto a=take(extreme.input(DType::f32,{1,2}));
    GraphParameters ep;ep.class_targets={0};
    auto el=take(extreme.operation(GraphOp::label_smoothed_cross_entropy,std::array{a},ep));
    ep.class_targets={1};
    auto wrong=take(extreme.operation(GraphOp::label_smoothed_cross_entropy,std::array{a},ep));
    auto av=tensor_test::make({1,2},{1000,-1000});
    const std::array ab{InputBinding{a,av.view()}};
    auto er=take(extreme.execute(ab,std::array{el,wrong}));
    check(er[0].view(),{},{0});
    check(er[1].view(),{},{2000});
    auto eg=take(differentiate_seeded(extreme,ab,wrong,seed.view(),std::array{a}));
    check(eg[0].view(),{1,2},{2,-2});
}
