// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    const auto p=take(g.input(DType::f32,{2,2}));
    const auto t=take(g.input(DType::f32,{2,2}));
    const auto m=take(g.input(DType::u8,{2,2}));
    const auto wrong=take(g.input(DType::u8,{4}));
    GraphParameters options;options.huber_delta=2;
    const auto before=g.nodes().size();
    auto bad=g.operation(GraphOp::masked_huber_loss,std::array{p,t,wrong},options);
    REQUIRE(!bad && bad.error().code==ErrorCode::bounds);
    bad=g.operation(GraphOp::masked_huber_loss,std::array{p,t,t},options);
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    REQUIRE(!g.operation(GraphOp::masked_huber_loss,std::array{p,t},options));
    for(float d:{0.0f,-1.0f,std::numeric_limits<float>::infinity()}) {
        GraphParameters invalid;invalid.huber_delta=d;
        bad=g.operation(GraphOp::masked_huber_loss,std::array{p,t,m},invalid);
        REQUIRE(!bad && bad.error().code==ErrorCode::bounds);
    }
    REQUIRE(g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::masked_huber_loss,std::array{p,t,m},options));
    auto alias=take(g.operation(GraphOp::masked_huber_loss,std::array{p,p,m},options));
    options.masked_empty_zero=true;
    auto zero=take(g.operation(GraphOp::masked_huber_loss,std::array{p,t,m},options));
    options.huber_delta=std::numeric_limits<float>::max();
    auto overflow=take(g.operation(GraphOp::masked_huber_loss,std::array{p,t,m},options));
    auto pv=tensor_test::make({2,2},{0.5,100,-100,5});
    auto tv=tensor_test::make({2,2},{0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{2,2}));
    mv.view().storage[0]=std::byte{1};mv.view().storage[3]=std::byte{1};
    const std::array b{InputBinding{p,pv.view()},InputBinding{t,tv.view()},InputBinding{m,mv.view()}};
    auto r=take(g.execute(b,std::array{loss,alias}));
    check(r[0].view(),{},{4.0625});
    check(r[1].view(),{},{0});
    auto seed=tensor_test::make({}, {2});
    auto vg=take(differentiate_seeded(g,b,loss,seed.view(),std::array{p,t}));
    check(vg[0].view(),{2,2},{0.5,0,0,2});
    check(vg[1].view(),{2,2},{-0.5,0,0,-2});
    auto maskgrad=differentiate_seeded(g,b,loss,seed.view(),std::array{m});
    REQUIRE(!maskgrad && maskgrad.error().code==ErrorCode::dtype);
    mv.view().storage[1]=std::byte{2};
    auto byte=g.execute(b,std::array{loss});
    REQUIRE(!byte && byte.error().code==ErrorCode::bounds);
    mv.view().storage[1]=std::byte{0};
    REQUIRE(write_f32(pv.view(),Shape{0,1},std::numeric_limits<float>::infinity()));
    auto nonfinite=g.execute(b,std::array{loss});
    REQUIRE(!nonfinite && nonfinite.error().code==ErrorCode::bounds);
    REQUIRE(write_f32(pv.view(),Shape{0,1},100));
    REQUIRE(write_f32(pv.view(),Shape{0,0},std::numeric_limits<float>::max()));
    auto of=g.execute(b,std::array{overflow});
    REQUIRE(!of && of.error().code==ErrorCode::overflow);
    REQUIRE(write_f32(pv.view(),Shape{0,0},0.5));
    mv.view().storage[0]=std::byte{0};mv.view().storage[3]=std::byte{0};
    auto empty=g.execute(b,std::array{loss});
    REQUIRE(!empty && empty.error().code==ErrorCode::bounds);
    auto z=take(g.execute(b,std::array{zero}));
    check(z[0].view(),{},{0});
    auto zg=take(differentiate_seeded(g,b,zero,seed.view(),std::array{p,t}));
    check(zg[0].view(),{2,2},{0,0,0,0});
    check(zg[1].view(),{2,2},{0,0,0,0});

    Graph composed;
    auto a=take(composed.input(DType::f32,{3}));
    auto v=take(composed.input(DType::f32,{3}));
    auto threshold=take(composed.constant(tensor_test::make({}, {0})));
    auto mask=take(composed.operation(GraphOp::gt,std::array{a,threshold}));
    GraphParameters hp;hp.huber_delta=2;
    auto ml=take(composed.operation(GraphOp::masked_huber_loss,std::array{a,v,mask},hp));
    auto av=tensor_test::make({3},{-2,1,3});
    auto vv=tensor_test::make({3},{0,0,1});
    const std::array cb{InputBinding{a,av.view()},InputBinding{v,vv.view()}};
    auto cv=take(composed.execute(cb,std::array{ml}));
    check(cv[0].view(),{},{1.25});
    auto cg=take(differentiate(composed,cb,ml,std::array{a,v}));
    check(cg[0].view(),{3},{0,0.5,1});
    check(cg[1].view(),{3},{0,-0.5,-1});
}
