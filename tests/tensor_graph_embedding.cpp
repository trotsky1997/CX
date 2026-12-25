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
    auto table=take(g.input(DType::f32,{4,2}));
    auto rank=take(g.input(DType::f32,{4}));
    auto mask=take(g.input(DType::u8,{4,2}));
    GraphParameters p;p.embedding_indices_shape={2,2};p.selected_indices={2,1,2,0};
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table,rank},p));
    REQUIRE(!g.operation(GraphOp::embedding,std::array{rank},p));
    REQUIRE(!g.operation(GraphOp::embedding,std::array{mask},p));
    auto bad=p;bad.embedding_indices_shape={4,1,1,1,1,1,1,1};
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    bad=p;bad.embedding_indices_shape={3};
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    bad=p;bad.selected_indices[0]=-1;
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    bad=p;bad.selected_indices[0]=4;
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    bad=p;bad.embedding_padding_idx=-1;
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    bad.embedding_padding_idx=4;
    REQUIRE(!g.operation(GraphOp::embedding,std::array{table},bad));
    REQUIRE(g.nodes().size()==before);
    auto r=take(g.operation(GraphOp::embedding,std::array{table},p));
    p.embedding_padding_idx=2;
    auto padded=take(g.operation(GraphOp::embedding,std::array{table},p));
    GraphParameters scalar;scalar.selected_indices={3};
    auto single=take(g.operation(GraphOp::embedding,std::array{table},scalar));
    GraphParameters empty;empty.embedding_indices_shape={0,2};
    auto en=take(g.operation(GraphOp::embedding,std::array{table},empty));
    auto tv=tensor_test::make({4,2},{1,2,3,4,5,6,7,8});
    auto rv=tensor_test::make({4},{0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{4,2}));
    const std::array b{InputBinding{table,tv.view()},InputBinding{rank,rv.view()},InputBinding{mask,mv.view()}};
    auto out=take(g.execute(b,std::array{r,padded,single,en}));
    check(out[0].view(),{2,2,2},{5,6,3,4,5,6,1,2});
    check(out[1].view(),{2,2,2},{5,6,3,4,5,6,1,2});
    check(out[2].view(),{2},{7,8});
    check(out[3].view(),{0,2,2},{});
    auto seed=tensor_test::make({2,2,2},{1,2,3,4,5,6,7,8});
    auto vg=take(differentiate_seeded(g,b,r,seed.view(),std::array{table}));
    check(vg[0].view(),{4,2},{7,8,3,4,6,8,0,0});
    auto pg=take(differentiate_seeded(g,b,padded,seed.view(),std::array{table}));
    check(pg[0].view(),{4,2},{7,8,3,4,0,0,0,0});
    auto sseed=tensor_test::make({2},{9,10});
    auto sg=take(differentiate_seeded(g,b,single,sseed.view(),std::array{table}));
    check(sg[0].view(),{4,2},{0,0,0,0,0,0,9,10});
    auto eseed=take(Tensor::allocate(DType::f32,{0,2,2}));
    auto eg=take(differentiate_seeded(g,b,en,eseed.view(),std::array{table}));
    check(eg[0].view(),{4,2},{0,0,0,0,0,0,0,0});
    std::stop_source cancel;cancel.request_stop();
    auto stopped=g.execute(b,std::array{r},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
}
