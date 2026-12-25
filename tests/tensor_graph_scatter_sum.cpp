// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph g;
    auto x=take(g.input(DType::f32,{2,3}));
    auto u=take(g.input(DType::f32,{2,2}));
    auto wrong=take(g.input(DType::f32,{1,2}));
    auto mask=take(g.input(DType::u8,{2,2}));
    GraphParameters p;p.axis=1;p.selected_indices={1,1};
    const auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,wrong},p));
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,mask},p));
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x},p));
    GraphParameters invalid=p;invalid.axis={};
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,u},invalid));
    invalid=p;invalid.axis=2;
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,u},invalid));
    invalid=p;invalid.selected_indices={-1,1};
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,u},invalid));
    invalid=p;invalid.selected_indices={3,1};
    REQUIRE(!g.operation(GraphOp::scatter_sum,std::array{x,u},invalid));
    REQUIRE(g.nodes().size()==before);
    auto with=take(g.operation(GraphOp::scatter_sum,std::array{x,u},p));
    p.scatter_include_base=false;
    auto without=take(g.operation(GraphOp::scatter_sum,std::array{x,u},p));
    auto xv=tensor_test::make({2,3},{10,20,30,40,50,60});
    auto uv=tensor_test::make({2,2},{8,2,4,6});
    auto wv=tensor_test::make({1,2},{0,0});
    auto mv=take(Tensor::allocate(DType::u8,{2,2}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{u,uv.view()},InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()}};
    auto r=take(g.execute(b,std::array{with,without}));
    check(r[0].view(),{2,3},{10,30,30,40,60,60});
    check(r[1].view(),{2,3},{0,10,0,0,10,0});
    auto seed=tensor_test::make({2,3},{1,3,5,7,9,11});
    auto vg=take(differentiate_seeded(g,b,with,seed.view(),std::array{x,u}));
    check(vg[0].view(),{2,3},{1,3,5,7,9,11});
    check(vg[1].view(),{2,2},{3,3,9,9});
    vg=take(differentiate_seeded(g,b,without,seed.view(),std::array{x,u}));
    check(vg[0].view(),{2,3},{0,0,0,0,0,0});
    check(vg[1].view(),{2,2},{3,3,9,9});
    Graph alias;
    auto ax=take(alias.input(DType::f32,{2}));
    GraphParameters ap;ap.axis=0;ap.selected_indices={1,1};
    auto ar=take(alias.operation(GraphOp::scatter_sum,std::array{ax,ax},ap));
    ap.scatter_include_base=false;
    auto an=take(alias.operation(GraphOp::scatter_sum,std::array{ax,ax},ap));
    auto av=tensor_test::make({2},{2,4});
    auto aseed=tensor_test::make({2},{3,5});
    const std::array ab{InputBinding{ax,av.view()}};
    auto ao=take(alias.execute(ab,std::array{ar,an}));
    check(ao[0].view(),{2},{2,10});
    check(ao[1].view(),{2},{0,6});
    auto argrad=take(differentiate_seeded(alias,ab,ar,aseed.view(),std::array{ax}));
    check(argrad[0].view(),{2},{8,10});
    auto angrad=take(differentiate_seeded(alias,ab,an,aseed.view(),std::array{ax}));
    check(angrad[0].view(),{2},{5,5});
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{with},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);

    Graph empty;
    auto ex=take(empty.input(DType::f32,{2,3}));
    auto eu=take(empty.input(DType::f32,{2,0}));
    GraphParameters ep;ep.axis=1;
    auto ew=take(empty.operation(GraphOp::scatter_sum,std::array{ex,eu},ep));
    ep.scatter_include_base=false;
    auto en=take(empty.operation(GraphOp::scatter_sum,std::array{ex,eu},ep));
    auto ev=take(Tensor::allocate(DType::f32,{2,0}));
    const std::array eb{InputBinding{ex,xv.view()},InputBinding{eu,ev.view()}};
    auto e=take(empty.execute(eb,std::array{ew,en}));
    check(e[0].view(),{2,3},{10,20,30,40,50,60});
    check(e[1].view(),{2,3},{0,0,0,0,0,0});
    auto eg=take(differentiate_seeded(empty,eb,ew,seed.view(),std::array{ex,eu}));
    check(eg[0].view(),{2,3},{1,3,5,7,9,11});
    check(eg[1].view(),{2,0},{});
}
