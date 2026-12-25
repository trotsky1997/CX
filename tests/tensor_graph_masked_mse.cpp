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
    const auto badshape=take(g.input(DType::u8,{1,2}));
    auto before=g.nodes().size();
    auto bad=g.operation(GraphOp::masked_mean_squared_error,std::array{p,t,badshape});
    REQUIRE(!bad && bad.error().code==ErrorCode::bounds);
    bad=g.operation(GraphOp::masked_mean_squared_error,std::array{p,t,t});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    REQUIRE(!g.operation(GraphOp::masked_mean_squared_error,std::array{p,t}) && g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::masked_mean_squared_error,std::array{p,t,m}));
    auto same=take(g.operation(GraphOp::masked_mean_squared_error,std::array{p,p,m}));
    GraphParameters options;options.masked_empty_zero=true;
    auto zero=take(g.operation(GraphOp::masked_mean_squared_error,std::array{p,t,m},options));
    auto pv=tensor_test::make({2,2},{1,3,-4,5});
    auto tv=tensor_test::make({2,2},{0,0,0,2});
    auto mv=take(Tensor::allocate(DType::u8,{2,2}));
    mv.view().storage[0]=std::byte{1};mv.view().storage[3]=std::byte{1};
    const std::array b{InputBinding{p,pv.view()},InputBinding{t,tv.view()},InputBinding{m,mv.view()}};
    auto f=take(g.execute(b,std::array{loss,same}));
    check(f[0].view(),{},{5});
    check(f[1].view(),{},{0});
    auto seed=tensor_test::make({}, {2});
    auto grad=take(differentiate_seeded(g,b,loss,seed.view(),std::array{p,t}));
    check(grad[0].view(),{2,2},{2,0,0,6});
    check(grad[1].view(),{2,2},{-2,0,0,-6});
    auto alias=take(differentiate_seeded(g,b,same,seed.view(),std::array{p}));
    check(alias[0].view(),{2,2},{0,0,0,0});
    auto mask_grad=differentiate_seeded(g,b,loss,seed.view(),std::array{m});
    REQUIRE(!mask_grad && mask_grad.error().code==ErrorCode::dtype);
    mv.view().storage[1]=std::byte{2};
    auto invalid=g.execute(b,std::array{loss});
    REQUIRE(!invalid && invalid.error().code==ErrorCode::bounds);
    mv.view().storage[1]=std::byte{0};
    REQUIRE(write_f32(pv.view(),Shape{0,1},std::numeric_limits<float>::infinity()));
    auto nf=g.execute(b,std::array{loss});
    REQUIRE(!nf && nf.error().code==ErrorCode::bounds);
    REQUIRE(write_f32(pv.view(),Shape{0,1},3));
    REQUIRE(write_f32(pv.view(),Shape{0,0},1e20f));
    auto of=g.execute(b,std::array{loss});
    REQUIRE(!of && of.error().code==ErrorCode::overflow);
    REQUIRE(write_f32(pv.view(),Shape{0,0},1));
    mv.view().storage[0]=std::byte{0};mv.view().storage[3]=std::byte{0};
    auto excluded=g.execute(b,std::array{loss});
    REQUIRE(!excluded && excluded.error().code==ErrorCode::bounds);
    auto zr=take(g.execute(b,std::array{zero}));
    check(zr[0].view(),{},{0});
    auto zg=take(differentiate_seeded(g,b,zero,seed.view(),std::array{p,t}));
    check(zg[0].view(),{2,2},{0,0,0,0});
    check(zg[1].view(),{2,2},{0,0,0,0});

    Graph composed;
    auto a=take(composed.input(DType::f32,{3}));
    auto v=take(composed.input(DType::f32,{3}));
    auto threshold=take(composed.constant(tensor_test::make({}, {0})));
    auto mask=take(composed.operation(GraphOp::gt,std::array{a,threshold}));
    auto ml=take(composed.operation(GraphOp::masked_mean_squared_error,std::array{a,v,mask}));
    auto av=tensor_test::make({3},{-2,1,3});
    auto vv=tensor_test::make({3},{0,0,1});
    const std::array cb{InputBinding{a,av.view()},InputBinding{v,vv.view()}};
    auto cr=take(composed.execute(cb,std::array{ml}));
    check(cr[0].view(),{},{2.5});
    auto cg=take(differentiate(composed,cb,ml,std::array{a,v}));
    check(cg[0].view(),{3},{0,1,2});
    check(cg[1].view(),{3},{0,-1,-2});
}
