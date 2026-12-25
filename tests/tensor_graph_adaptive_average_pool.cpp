// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/adaptive_pool.hpp>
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
    auto x=take(g.input(DType::f32,{1,1,3,3}));
    auto wrong=take(g.input(DType::f32,{3,3}));
    auto mask=take(g.input(DType::u8,{1,1,3,3}));
    auto spatial_empty=take(g.input(DType::f32,{1,1,0,3}));
    GraphParameters p;p.adaptive_output_height=2;p.adaptive_output_width=2;
    auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::average_adaptive_pool2d,std::array{x,wrong},p));
    REQUIRE(!g.operation(GraphOp::average_adaptive_pool2d,std::array{wrong},p));
    REQUIRE(!g.operation(GraphOp::average_adaptive_pool2d,std::array{mask},p));
    REQUIRE(!g.operation(GraphOp::average_adaptive_pool2d,std::array{spatial_empty},p));
    auto invalid=p;invalid.adaptive_output_width=0;
    REQUIRE(!g.operation(GraphOp::average_adaptive_pool2d,std::array{x},invalid));
    REQUIRE(g.nodes().size()==before);
    auto r=take(g.operation(GraphOp::average_adaptive_pool2d,std::array{x},p));
    auto xv=tensor_test::make({1,1,3,3},{1,2,3,4,5,6,7,8,9});
    auto wv=tensor_test::make({3,3},{0,0,0,0,0,0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{1,1,3,3}));
    auto ev=take(Tensor::allocate(DType::f32,{1,1,0,3}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()},InputBinding{spatial_empty,ev.view()}};
    auto out=take(g.execute(b,std::array{r}));
    check(out[0].view(),{1,1,2,2},{3,4,6,7});
    auto seed=tensor_test::make({1,1,2,2},{4,8,12,16});
    auto vg=take(differentiate_seeded(g,b,r,seed.view(),std::array{x}));
    check(vg[0].view(),{1,1,3,3},{1,3,2,4,10,6,3,7,4});
    auto bad_seed=average_adaptive_pool2d_backward(xv.view(),wv.view(),2,2);
    REQUIRE(!bad_seed && bad_seed.error().code==ErrorCode::incompatible_shape);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=average_adaptive_pool2d_backward(xv.view(),seed.view(),2,2,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    Graph up;
    auto a=take(up.input(DType::f32,{1,1,1,2}));
    GraphParameters ap;ap.adaptive_output_height=1;ap.adaptive_output_width=3;
    auto ar=take(up.operation(GraphOp::average_adaptive_pool2d,std::array{a},ap));
    auto av=tensor_test::make({1,1,1,2},{2,6});
    const std::array ab{InputBinding{a,av.view()}};
    auto ao=take(up.execute(ab,std::array{ar}));
    check(ao[0].view(),{1,1,1,3},{2,4,6});
    auto as=tensor_test::make({1,1,1,3},{1,4,5});
    auto ag=take(differentiate_seeded(up,ab,ar,as.view(),std::array{a}));
    check(ag[0].view(),{1,1,1,2},{3,7});
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,1,3,3}));
    auto er=take(empty.operation(GraphOp::average_adaptive_pool2d,std::array{ex},p));
    auto exv=take(Tensor::allocate(DType::f32,{0,1,3,3}));
    auto esv=take(Tensor::allocate(DType::f32,{0,1,2,2}));
    const std::array eb{InputBinding{ex,exv.view()}};
    auto eo=take(empty.execute(eb,std::array{er}));
    check(eo[0].view(),{0,1,2,2},{});
    auto eg=take(differentiate_seeded(empty,eb,er,esv.view(),std::array{ex}));
    check(eg[0].view(),{0,1,3,3},{});
}
