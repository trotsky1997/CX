// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,2}));
    auto t=take(g.input(DType::f32,{2,2}));
    auto mismatch=take(g.input(DType::f32,{1,2}));
    auto u8=take(g.input(DType::u8,{2,2}));
    auto empty=take(g.input(DType::f32,{0,2}));
    const auto before=g.nodes().size();
    auto bad=g.operation(GraphOp::mean_absolute_error,std::array{x,mismatch});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    bad=g.operation(GraphOp::mean_absolute_error,std::array{x,u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::mean_absolute_error,std::array{empty,empty});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_shape);
    REQUIRE(!g.operation(GraphOp::mean_absolute_error,std::array{x}) && g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::mean_absolute_error,std::array{x,t}));
    auto same=take(g.operation(GraphOp::mean_absolute_error,std::array{x,x}));
    auto xv=tensor_test::make({2,2},{1,3,-3,2});
    auto tv=tensor_test::make({2,2},{1,1,0,1});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{t,tv.view()}};
    auto result=take(g.execute(bindings,std::array{loss,same}));
    check(result[0].view(),{},{1.5});
    check(result[1].view(),{},{0});
    auto grad=take(differentiate(g,bindings,loss,std::array{x,t}));
    check(grad[0].view(),{2,2},{0,0.25,-0.25,0.25});
    check(grad[1].view(),{2,2},{0,-0.25,0.25,-0.25});
    auto seed=tensor_test::make({}, {4});
    auto sg=take(differentiate_seeded(g,bindings,loss,seed.view(),std::array{x,t}));
    check(sg[0].view(),{2,2},{0,1,-1,1});
    check(sg[1].view(),{2,2},{0,-1,1,-1});
    auto alias=take(differentiate_seeded(g,bindings,same,seed.view(),std::array{x}));
    check(alias[0].view(),{2,2},{0,0,0,0});
    REQUIRE(write_f32(tv.view(),Shape{0,0},std::numeric_limits<float>::quiet_NaN()));
    auto invalid=g.execute(bindings,std::array{loss});
    REQUIRE(!invalid && invalid.error().code==ErrorCode::invalid_data);
    auto invalid_grad=differentiate(g,bindings,loss,std::array{x,t});
    REQUIRE(!invalid_grad && invalid_grad.error().code==ErrorCode::invalid_data);

    Graph scalars;
    auto p=take(scalars.input(DType::f32,{}));
    auto q=take(scalars.input(DType::f32,{}));
    auto l=take(scalars.operation(GraphOp::mean_absolute_error,std::array{p,q}));
    auto pv=tensor_test::make({}, {1e20f});
    auto qv=tensor_test::make({}, {0});
    const std::array sb{InputBinding{p,pv.view()},InputBinding{q,qv.view()}};
    auto r=take(scalars.execute(sb,std::array{l}));
    check(r[0].view(),{},{1e20f});
    auto s=take(differentiate(scalars,sb,l,std::array{p,q}));
    check(s[0].view(),{},{1});
    check(s[1].view(),{},{-1});
    REQUIRE(write_f32(pv.view(),Shape{},std::numeric_limits<float>::max()));
    REQUIRE(write_f32(qv.view(),Shape{},-std::numeric_limits<float>::max()));
    auto overflow=scalars.execute(sb,std::array{l});
    REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow);
}
