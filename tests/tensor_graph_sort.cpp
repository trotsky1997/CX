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
    for(auto e:expected) {
        auto x=take(read_f32(v,index_from_linear(shape,i++)));
        if(std::isnan(e)) REQUIRE(std::isnan(x));
        else REQUIRE(x==e);
        if(e==0) REQUIRE(std::signbit(x)==std::signbit(e));
    }
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,3}));
    auto scalar=take(g.input(DType::f32,{}));
    auto u8=take(g.input(DType::u8,{2,3}));
    auto before=g.nodes().size();
    GraphParameters p;p.axis=2;
    auto bad=g.operation(GraphOp::sort_values,std::array{x},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::sort_values,std::array{scalar});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=g.operation(GraphOp::sort_values,std::array{u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    REQUIRE(!g.operation(GraphOp::sort_values,std::array{x,scalar}) && g.nodes().size()==before);
    auto rows=take(g.operation(GraphOp::sort_values,std::array{x}));
    p.axis=0;p.sort_descending=true;
    auto cols=take(g.operation(GraphOp::sort_values,std::array{x},p));
    REQUIRE(g.nodes()[rows].shape==Shape({2,3}) && g.nodes()[rows].parameters.axis==1);
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    auto val=tensor_test::make({2,3},{3,1,1,nan,2,-1});
    const std::array b{InputBinding{x,val.view()}};
    auto r=take(g.execute(b,std::array{rows,cols}));
    check(r[0].view(),{2,3},{1,1,3,-1,2,nan});
    check(r[1].view(),{2,3},{3,2,1,nan,1,-1});
    auto seed=tensor_test::make({2,3},{10,20,30,40,50,60});
    auto rg=take(differentiate_seeded(g,b,rows,seed.view(),std::array{x}));
    check(rg[0].view(),{2,3},{30,10,20,60,50,40});
    auto cg=take(differentiate_seeded(g,b,cols,seed.view(),std::array{x}));
    check(cg[0].view(),{2,3},{10,50,30,40,20,60});

    Graph edges;
    auto zeros=take(edges.constant(tensor_test::make({4},{0.0f,-0.0f,-1,2})));
    auto empty=take(edges.constant(take(Tensor::allocate(DType::f32,{2,0}))));
    auto zs=take(edges.operation(GraphOp::sort_values,std::array{zeros}));
    auto es=take(edges.operation(GraphOp::sort_values,std::array{empty}));
    auto e=take(edges.execute({},std::array{zs,es}));
    check(e[0].view(),{4},{-1,0.0f,-0.0f,2});
    check(e[1].view(),{2,0},{});
    auto zseed=tensor_test::make({4},{1,2,3,4});
    auto zg=take(differentiate_seeded(edges,{},zs,zseed.view(),std::array{zeros}));
    check(zg[0].view(),{4},{2,3,1,4});
    auto eseed=take(Tensor::allocate(DType::f32,{2,0}));
    auto eg=take(differentiate_seeded(edges,{},es,eseed.view(),std::array{empty}));
    check(eg[0].view(),{2,0},{});
}
