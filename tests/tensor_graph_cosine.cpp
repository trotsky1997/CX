// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) {
        auto x=take(read_f32(v,index_from_linear(shape,i++)));
        if(std::isnan(e)) REQUIRE(std::isnan(x));
        else REQUIRE(std::abs(x-e)<1e-6f);
    }
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{3,2}));
    auto y=take(graph.input(DType::f32,{1,2}));
    auto badshape=take(graph.input(DType::f32,{2,3}));
    auto dtype=take(graph.input(DType::u8,{1,2}));
    auto scalar=take(graph.input(DType::f32,{}));
    const auto before=graph.nodes().size();
    GraphParameters p;p.axis=2;
    auto bad=graph.operation(GraphOp::cosine_similarity,std::array{x,y},p);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=graph.operation(GraphOp::cosine_similarity,std::array{x,badshape});
    REQUIRE(!bad && bad.error().code==ErrorCode::incompatible_shape);
    bad=graph.operation(GraphOp::cosine_similarity,std::array{x,dtype});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    bad=graph.operation(GraphOp::cosine_similarity,std::array{scalar,scalar});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    REQUIRE(!graph.operation(GraphOp::cosine_similarity,std::array{x}) && graph.nodes().size()==before);
    auto out=take(graph.operation(GraphOp::cosine_similarity,std::array{x,y}));
    REQUIRE(graph.nodes()[out].shape==Shape({3}) && graph.nodes()[out].parameters.axis==1);
    auto same=take(graph.operation(GraphOp::cosine_similarity,std::array{y,y}));
    auto xv=tensor_test::make({3,2},{1,0,0,1,0,0});
    auto yv=tensor_test::make({1,2},{1,1});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{y,yv.view()}};
    auto result=take(graph.execute(bindings,std::array{out,same}));
    const float halfroot=std::sqrt(0.5f);
    check(result[0].view(),{3},{halfroot,halfroot,0});
    check(result[1].view(),{1},{1});
    auto seed=tensor_test::make({3},{2,4,7});
    auto vg=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{x,y}));
    check(vg[0].view(),{3,2},{0,2*halfroot,4*halfroot,0,0,0});
    check(vg[1].view(),{1,2},{-halfroot,halfroot});
    auto scalarseed=tensor_test::make({1},{3});
    auto aliasgrad=take(differentiate_seeded(graph,bindings,same,scalarseed.view(),std::array{y}));
    check(aliasgrad[0].view(),{1,2},{0,0});

    Graph cols;
    auto a=take(cols.input(DType::f32,{2,2}));
    auto b=take(cols.input(DType::f32,{2,1}));
    p.axis=0;p.keep_dims=true;
    auto c=take(cols.operation(GraphOp::cosine_similarity,std::array{a,b},p));
    REQUIRE(cols.nodes()[c].shape==Shape({1,2}));
    auto av=tensor_test::make({2,2},{3,0,0,4});
    auto bv=tensor_test::make({2,1},{1,0});
    const std::array cb{InputBinding{a,av.view()},InputBinding{b,bv.view()}};
    auto cv=take(cols.execute(cb,std::array{c}));
    check(cv[0].view(),{1,2},{1,0});
    auto cs=tensor_test::make({1,2},{2,3});
    auto cg=take(differentiate_seeded(cols,cb,c,cs.view(),std::array{a,b}));
    check(cg[0].view(),{2,2},{0,0.75f,0,0});
    check(cg[1].view(),{2,1},{0,3});

    Graph edges;
    auto l=take(edges.constant(take(Tensor::allocate(DType::f32,{2,0}))));
    auto r=take(edges.constant(take(Tensor::allocate(DType::f32,{1,0}))));
    auto e=take(edges.operation(GraphOp::cosine_similarity,std::array{l,r}));
    auto ev=take(edges.execute({},std::array{e}));
    check(ev[0].view(),{2},{0,0});
    auto es=tensor_test::make({2},{1,2});
    auto eg=take(differentiate_seeded(edges,{},e,es.view(),std::array{l,r}));
    check(eg[0].view(),{2,0},{});
    check(eg[1].view(),{1,0},{});

    {
    Graph cg;
    auto cx=take(cg.input(DType::f32,{1,2}));
    auto cy=take(cg.input(DType::f32,{3,2}));
    auto co=take(cg.operation(GraphOp::cosine_similarity,std::array{cx,cy}));
    auto cv=tensor_test::make({1,2},{1,0});
    auto cw=tensor_test::make({3,2},{0,1,0,1,0,1});
    const float big=std::numeric_limits<float>::max();
    auto cs=tensor_test::make({3},{big,1,-big});
    const std::array cb{InputBinding{cx,cv.view()},InputBinding{cy,cw.view()}};
    auto cf=take(cg.execute(cb,std::array{co}));
    REQUIRE(take(read_f32(cf[0].view(),Shape{0}))==0);
    auto cgrad=take(differentiate_seeded(cg,cb,co,cs.view(),std::array{cx,cy}));
    REQUIRE(take(read_f32(cgrad[0].view(),Shape{0,1}))==1);
    REQUIRE(take(read_f32(cgrad[1].view(),Shape{0,0}))==big);
    REQUIRE(take(read_f32(cgrad[1].view(),Shape{2,0}))==-big);
    REQUIRE(write_f32(cs.view(),Shape{1},2));
    REQUIRE(take(read_f32(cgrad[0].view(),Shape{0,1}))==1);
    }
}
