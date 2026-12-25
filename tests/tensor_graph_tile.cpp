// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> data) {
    REQUIRE(v.shape() == shape && elements(shape).value() == data.size());
    std::size_t i=0;
    for(float n:data) REQUIRE(take(read_f32(v,index_from_linear(shape,i++))) == n);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,2}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    auto bad_rank=graph.operation(GraphOp::tile,std::array{x},p);
    REQUIRE(!bad_rank && bad_rank.error().code==ErrorCode::invalid_shape);
    p.tile_repetitions={(std::numeric_limits<std::size_t>::max)(),1};
    auto huge=graph.operation(GraphOp::tile,std::array{x},p);
    REQUIRE(!huge && huge.error().code==ErrorCode::overflow && graph.nodes().size()==before);
    p.tile_repetitions={2,3};
    auto y=take(graph.operation(GraphOp::tile,std::array{x},p));
    REQUIRE(graph.nodes()[y].shape==Shape({4,6}));
    auto xv=tensor_test::make({2,2},{1,2,3,4});
    const std::array bindings{InputBinding{x,xv.view()}};
    auto fwd=take(graph.execute(bindings,std::array{y}));
    check(fwd[0].view(),{4,6},{1,2,1,2,1,2,3,4,3,4,3,4,1,2,1,2,1,2,3,4,3,4,3,4});
    auto seed=take(Tensor::allocate(DType::f32,{4,6}));
    for(std::size_t k=0;k<24;++k) REQUIRE(write_f32(seed.view(),index_from_linear({4,6},k),float(k+1)));
    auto g=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x}));
    check(g[0].view(),{2,2},{54,60,90,96});

    p.tile_repetitions={0,2};
    auto empty=take(graph.operation(GraphOp::tile,std::array{x},p));
    auto ev=take(graph.execute(bindings,std::array{empty}));
    check(ev[0].view(),{0,4},{});
    auto empty_seed=take(Tensor::allocate(DType::f32,{0,4}));
    auto eg=take(differentiate_seeded(graph,bindings,empty,empty_seed.view(),std::array{x}));
    check(eg[0].view(),{2,2},{0,0,0,0});

    Graph scalar;
    auto a=take(scalar.input(DType::f32,{}));
    auto s=take(scalar.operation(GraphOp::tile,std::array{a}));
    auto av=tensor_test::make({}, {7});
    const std::array sb{InputBinding{a,av.view()}};
    auto sf=take(scalar.execute(sb,std::array{s}));
    check(sf[0].view(),{},{7});
    auto sg=take(differentiate(scalar,sb,s,std::array{a}));
    check(sg[0].view(),{},{1});

    Graph precise;
    auto t=take(precise.input(DType::f32,{1,2}));
    p.tile_repetitions={1,3};
    auto ty=take(precise.operation(GraphOp::tile,std::array{t},p));
    auto tv=tensor_test::make({1,2},{1,2});
    const std::array tb{InputBinding{t,tv.view()}};
    auto weighted=tensor_test::make({1,6},{1e10f,-1e10f,1,2,-1e10f,1e10f});
    auto tg=take(differentiate_seeded(precise,tb,ty,weighted.view(),std::array{t}));
    check(tg[0].view(),{1,2},{1,2});

    Graph source_empty;
    auto z=take(source_empty.input(DType::f32,{0,2}));
    p.tile_repetitions={2,3};
    auto zy=take(source_empty.operation(GraphOp::tile,std::array{z},p));
    auto zv=take(Tensor::allocate(DType::f32,{0,2}));
    auto zs=take(Tensor::allocate(DType::f32,{0,6}));
    const std::array zb{InputBinding{z,zv.view()}};
    auto zg=take(differentiate_seeded(source_empty,zb,zy,zs.view(),std::array{z}));
    check(zg[0].view(),{0,2},{});
}
