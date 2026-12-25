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
    auto x=take(g.input(DType::f32,{2,5}));
    auto rank=take(g.input(DType::f32,{5}));
    auto mask=take(g.input(DType::u8,{2,5}));
    GraphParameters p;p.rotary_dimension=4;p.rotary_position_offset=1;p.rotary_theta=4;
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::rope,std::array{x,rank},p));
    REQUIRE(!g.operation(GraphOp::rope,std::array{rank},p));
    REQUIRE(!g.operation(GraphOp::rope,std::array{mask},p));
    auto bad=p;bad.rotary_dimension=3;
    REQUIRE(!g.operation(GraphOp::rope,std::array{x},bad));
    bad=p;bad.rotary_dimension=6;
    REQUIRE(!g.operation(GraphOp::rope,std::array{x},bad));
    bad=p;bad.rotary_theta=0;
    REQUIRE(!g.operation(GraphOp::rope,std::array{x},bad));
    bad.rotary_theta=std::numeric_limits<double>::infinity();
    REQUIRE(!g.operation(GraphOp::rope,std::array{x},bad));
    bad=p;bad.rotary_position_offset=std::numeric_limits<std::size_t>::max();
    REQUIRE(!g.operation(GraphOp::rope,std::array{x},bad));
    REQUIRE(g.nodes().size()==before);
    auto r=take(g.operation(GraphOp::rope,std::array{x},p));
    auto id=take(g.operation(GraphOp::rope,std::array{x}));
    auto xv=tensor_test::make({2,5},{1,0,2,0,99,0,3,0,4,88});
    auto rv=tensor_test::make({5},{0,0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{2,5}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{rank,rv.view()},InputBinding{mask,mv.view()}};
    auto out=take(g.execute(b,std::array{r,id}));
    const float c1=std::cos(1.0),s1=std::sin(1.0),ch=std::cos(.5),sh=std::sin(.5),c2=std::cos(2.0),s2=std::sin(2.0);
    check(out[0].view(),{2,5},{c1,s1,2*ch,2*sh,99,-3*s2,3*c2,-4*s1,4*c1,88});
    check(out[1].view(),{2,5},{1,0,2,0,99,0,3,0,4,88});
    auto seed=tensor_test::make({2,5},{1,2,3,4,5,6,7,8,9,10});
    auto vg=take(differentiate_seeded(g,b,r,seed.view(),std::array{x}));
    check(vg[0].view(),{2,5},{c1+2*s1,-s1+2*c1,3*ch+4*sh,-3*sh+4*ch,5,
        6*c2+7*s2,-6*s2+7*c2,8*c1+9*s1,-8*s1+9*c1,10});
    auto ig=take(differentiate_seeded(g,b,id,seed.view(),std::array{x}));
    check(ig[0].view(),{2,5},{1,2,3,4,5,6,7,8,9,10});
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{r},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);

    Graph batch;
    auto bx=take(batch.input(DType::f32,{2,1,2}));
    GraphParameters bp;bp.rotary_dimension=2;bp.rotary_position_offset=1;
    auto br=take(batch.operation(GraphOp::rope,std::array{bx},bp));
    auto bv=tensor_test::make({2,1,2},{1,0,0,1});
    const std::array bb{InputBinding{bx,bv.view()}};
    auto bo=take(batch.execute(bb,std::array{br}));
    check(bo[0].view(),{2,1,2},{c1,s1,-s1,c1});
    auto bs=tensor_test::make({2,1,2},{1,0,0,1});
    auto bg=take(differentiate_seeded(batch,bb,br,bs.view(),std::array{bx}));
    check(bg[0].view(),{2,1,2},{c1,-s1,s1,c1});
}
