// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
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
    auto prediction=take(g.input(DType::f32,{2,2}));
    auto target=take(g.input(DType::f32,{2,2}));
    auto mismatch=take(g.input(DType::f32,{1,2}));
    auto u8=take(g.input(DType::u8,{2,2}));
    auto empty=take(g.input(DType::f32,{2,0}));
    const auto before=g.nodes().size();
    auto bad=g.operation(GraphOp::mean_squared_error,std::array{prediction,mismatch});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    bad=g.operation(GraphOp::mean_squared_error,std::array{prediction,u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=g.operation(GraphOp::mean_squared_error,std::array{empty,empty});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_shape);
    REQUIRE(!g.operation(GraphOp::mean_squared_error,std::array{prediction}) && g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::mean_squared_error,std::array{prediction,target}));
    auto same=take(g.operation(GraphOp::mean_squared_error,std::array{prediction,prediction}));
    REQUIRE(g.nodes()[loss].dtype==DType::f32 && g.nodes()[loss].shape.empty());
    auto pv=tensor_test::make({2,2},{1,3,0,-2});
    auto tv=tensor_test::make({2,2},{0,1,0,2});
    const std::array bindings{InputBinding{prediction,pv.view()},InputBinding{target,tv.view()}};
    auto result=take(g.execute(bindings,std::array{loss,same}));
    check(result[0].view(),{},{5.25f});
    check(result[1].view(),{},{0});
    auto grad=take(differentiate(g,bindings,loss,std::array{prediction,target}));
    check(grad[0].view(),{2,2},{0.5f,1,0,-2});
    check(grad[1].view(),{2,2},{-0.5f,-1,0,2});
    auto seed=tensor_test::make({}, {3});
    auto vg=take(differentiate_seeded(g,bindings,loss,seed.view(),std::array{prediction,target}));
    check(vg[0].view(),{2,2},{1.5f,3,0,-6});
    check(vg[1].view(),{2,2},{-1.5f,-3,0,6});
    auto alias=take(differentiate_seeded(g,bindings,same,seed.view(),std::array{prediction}));
    check(alias[0].view(),{2,2},{0,0,0,0});
    REQUIRE(write_f32(pv.view(),Shape{0,0},std::numeric_limits<float>::quiet_NaN()));
    auto nan=g.execute(bindings,std::array{loss});
    REQUIRE(!nan && nan.error().code==ErrorCode::invalid_data);
    auto ng=differentiate(g,bindings,loss,std::array{prediction});
    REQUIRE(!ng && ng.error().code==ErrorCode::invalid_data);
    REQUIRE(write_f32(pv.view(),Shape{0,0},1e20f));
    auto overflow=g.execute(bindings,std::array{loss});
    REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow);

    Graph edge;
    auto a=take(edge.input(DType::f32,{}));
    auto b=take(edge.input(DType::f32,{}));
    auto l=take(edge.operation(GraphOp::mean_squared_error,std::array{a,b}));
    auto a_value=tensor_test::make({}, {4});
    auto b_value=tensor_test::make({}, {1});
    const std::array eb{InputBinding{a,a_value.view()},InputBinding{b,b_value.view()}};
    auto er=take(edge.execute(eb,std::array{l}));
    check(er[0].view(),{},{9});
    auto eg=take(differentiate(edge,eb,l,std::array{a,b}));
    check(eg[0].view(),{},{6});
    check(eg[1].view(),{},{-6});
}
