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
        else if(e==0) REQUIRE(x==0);
        else REQUIRE(std::abs((x-e)/e)<1e-6f);
    }
}
int main() {
    Graph graph;
    const auto x=take(graph.input(DType::f32,{3,2}));
    const auto scalar=take(graph.input(DType::f32,{}));
    const auto u8=take(graph.input(DType::u8,{2}));
    GraphParameters badaxis;badaxis.axis=2;
    const auto before=graph.nodes().size();
    auto bad=graph.operation(GraphOp::l2_norm,std::array{x},badaxis);
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=graph.operation(GraphOp::l2_norm,std::array{scalar});
    REQUIRE(!bad && bad.error().code==ErrorCode::invalid_axis);
    bad=graph.operation(GraphOp::l2_norm,std::array{u8});
    REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
    REQUIRE(!graph.operation(GraphOp::l2_norm,std::array{x,scalar}) && graph.nodes().size()==before);
    auto rows=take(graph.operation(GraphOp::l2_norm,std::array{x}));
    GraphParameters p;p.axis=0;p.keep_dims=true;
    auto cols=take(graph.operation(GraphOp::l2_norm,std::array{x},p));
    REQUIRE(graph.nodes()[rows].shape==Shape({3}) && graph.nodes()[rows].parameters.axis==1);
    REQUIRE(graph.nodes()[cols].shape==Shape({1,2}));
    auto value=tensor_test::make({3,2},{3,4,0,0,-4,3});
    const std::array bindings{InputBinding{x,value.view()}};
    auto result=take(graph.execute(bindings,std::array{rows,cols}));
    check(result[0].view(),{3},{5,0,5});
    check(result[1].view(),{1,2},{5,5});
    auto rowseed=tensor_test::make({3},{5,11,10});
    auto rowgrad=take(differentiate_seeded(graph,bindings,rows,rowseed.view(),std::array{x}));
    check(rowgrad[0].view(),{3,2},{3,4,0,0,-8,6});
    auto colseed=tensor_test::make({1,2},{10,15});
    auto colgrad=take(differentiate_seeded(graph,bindings,cols,colseed.view(),std::array{x}));
    check(colgrad[0].view(),{3,2},{6,12,0,0,-8,9});
    auto wrong=differentiate_seeded(graph,bindings,cols,rowseed.view(),std::array{x});
    REQUIRE(!wrong && wrong.error().code==ErrorCode::incompatible_shape);

    Graph edges;
    const auto extreme=take(edges.input(DType::f32,{3,2}));
    auto n=take(edges.operation(GraphOp::l2_norm,std::array{extreme}));
    auto e=take(edges.input(DType::f32,{2,0}));
    auto en=take(edges.operation(GraphOp::l2_norm,std::array{e}));
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    auto ev=tensor_test::make({3,2},{1e20f,0,1e-20f,0,nan,3});
    auto empty=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array eb{InputBinding{extreme,ev.view()},InputBinding{e,empty.view()}};
    auto er=take(edges.execute(eb,std::array{n,en}));
    check(er[0].view(),{3},{1e20f,1e-20f,nan});
    check(er[1].view(),{2},{0,0});
    auto seed=tensor_test::make({3},{2,3,4});
    auto eg=take(differentiate_seeded(edges,eb,n,seed.view(),std::array{extreme}));
    check(eg[0].view(),{3,2},{2,0,3,0,nan,nan});
    auto es=tensor_test::make({2},{1,2});
    auto emptygrad=take(differentiate_seeded(edges,eb,en,es.view(),std::array{e}));
    check(emptygrad[0].view(),{2,0},{});

    // Actual strided binding executes owning norm and seeded VJP.
    Graph strided;
    auto sx=take(strided.input(DType::f32,{2,2}));
    GraphParameters sp;sp.axis=1;sp.keep_dims=true;
    auto sn=take(strided.operation(GraphOp::l2_norm,std::array{sx},sp));
    auto backing=tensor_test::make({2,4},{99,3,99,4,99,0,99,0});
    auto layout=take(slice(backing.layout(),1,1,4,2));
    TensorView sv{layout,backing.view().storage};
    const std::array sb{InputBinding{sx,sv}};
    auto sr=take(strided.execute(sb,std::array{sn}));
    check(sr[0].view(),{2,1},{5,0});
    auto ss=tensor_test::make({2,1},{5,11});
    auto sg=take(differentiate_seeded(strided,sb,sn,ss.view(),std::array{sx}));
    check(sg[0].view(),{2,2},{3,4,0,0});
    REQUIRE(write_f32(backing.view(),Shape{0,1},42));
    REQUIRE(write_f32(ss.view(),Shape{0,0},100));
    check(sr[0].view(),{2,1},{5,0});
    check(sg[0].view(),{2,2},{3,4,0,0});
    std::stop_source stop; stop.request_stop();
    auto stopped=strided.execute(sb,std::array{sn},stop.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    auto cancelled=differentiate_seeded(strided,sb,sn,ss.view(),std::array{sx},stop.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
}
