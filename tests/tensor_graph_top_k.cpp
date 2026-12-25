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
    for(float e:expected) {
        auto x=take(read_f32(v,index_from_linear(shape,i++)));
        if(std::isnan(e)) REQUIRE(std::isnan(x));
        else REQUIRE(x==e);
        if(e==0) REQUIRE(std::signbit(x)==std::signbit(e));
    }
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,3}));
    auto scalar=take(graph.input(DType::f32,{}));
    auto u8=take(graph.input(DType::u8,{2,3}));
    auto before=graph.nodes().size();
    GraphParameters p;
    auto bad=graph.operation(GraphOp::top_k_values,std::array{x},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_shape);
    p.top_k_count=4;
    bad=graph.operation(GraphOp::top_k_values,std::array{x},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::bounds);
    p.top_k_count=2;p.axis=2;
    bad=graph.operation(GraphOp::top_k_values,std::array{x},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    p.axis.reset();
    bad=graph.operation(GraphOp::top_k_values,std::array{scalar},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=graph.operation(GraphOp::top_k_values,std::array{u8},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    REQUIRE(!graph.operation(GraphOp::top_k_values,std::array{x,x},p) && graph.nodes().size()==before);
    auto rows=take(graph.operation(GraphOp::top_k_values,std::array{x},p));
    p.axis=0;p.top_k_count=1;p.top_k_smallest=true;
    auto cols=take(graph.operation(GraphOp::top_k_values,std::array{x},p));
    p.axis.reset();p.top_k_count=0;p.top_k_smallest=false;
    auto zero=take(graph.operation(GraphOp::top_k_values,std::array{x},p));
    p.top_k_count=3;
    auto full=take(graph.operation(GraphOp::top_k_values,std::array{x},p));
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    auto val=tensor_test::make({2,3},{3,1,1,nan,2,-1});
    const std::array bindings{InputBinding{x,val.view()}};
    auto r=take(graph.execute(bindings,std::array{rows,cols,zero,full}));
    check(r[0].view(),{2,2},{3,1,2,-1});
    check(r[1].view(),{1,3},{3,1,-1});
    check(r[2].view(),{2,0},{});
    check(r[3].view(),{2,3},{3,1,1,2,-1,nan});
    auto seed=tensor_test::make({2,2},{10,20,30,40});
    auto rg=take(differentiate_seeded(graph,bindings,rows,seed.view(),std::array{x}));
    check(rg[0].view(),{2,3},{10,20,0,0,30,40});
    auto cs=tensor_test::make({1,3},{5,6,7});
    auto cg=take(differentiate_seeded(graph,bindings,cols,cs.view(),std::array{x}));
    check(cg[0].view(),{2,3},{5,6,0,0,0,7});
    auto zs=take(Tensor::allocate(DType::f32,{2,0}));
    auto zg=take(differentiate_seeded(graph,bindings,zero,zs.view(),std::array{x}));
    check(zg[0].view(),{2,3},{0,0,0,0,0,0});

    Graph edges;
    auto z=take(edges.constant(tensor_test::make({4},{0.0f,-0.0f,-1,2})));
    auto e=take(edges.constant(take(Tensor::allocate(DType::f32,{2,0}))));
    p.top_k_count=2;p.top_k_smallest=true;
    auto zt=take(edges.operation(GraphOp::top_k_values,std::array{z},p));
    p.top_k_count=0;
    auto et=take(edges.operation(GraphOp::top_k_values,std::array{e},p));
    auto ev=take(edges.execute({},std::array{zt,et}));
    check(ev[0].view(),{2},{-1,0.0f});
    check(ev[1].view(),{2,0},{});
    auto zseed=tensor_test::make({2},{1,2});
    auto zgrad=take(differentiate_seeded(edges,{},zt,zseed.view(),std::array{z}));
    check(zgrad[0].view(),{4},{2,0,1,0});
    auto egrad=take(differentiate_seeded(edges,{},et,zs.view(),std::array{e}));
    check(egrad[0].view(),{2,0},{});
}
