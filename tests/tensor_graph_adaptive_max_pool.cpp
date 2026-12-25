// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/adaptive_pool.hpp>
#include <array>
#include <cmath>
#include <limits>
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
    REQUIRE(!g.operation(GraphOp::max_adaptive_pool2d,std::array{x,wrong},p));
    REQUIRE(!g.operation(GraphOp::max_adaptive_pool2d,std::array{wrong},p));
    REQUIRE(!g.operation(GraphOp::max_adaptive_pool2d,std::array{mask},p));
    REQUIRE(!g.operation(GraphOp::max_adaptive_pool2d,std::array{spatial_empty},p));
    auto invalid=p;invalid.adaptive_output_height=0;
    REQUIRE(!g.operation(GraphOp::max_adaptive_pool2d,std::array{x},invalid));
    REQUIRE(g.nodes().size()==before);
    auto r=take(g.operation(GraphOp::max_adaptive_pool2d,std::array{x},p));
    auto xv=tensor_test::make({1,1,3,3},{1,2,3,4,5,6,7,8,9});
    auto wv=tensor_test::make({3,3},{0,0,0,0,0,0,0,0,0});
    auto mv=take(Tensor::allocate(DType::u8,{1,1,3,3}));
    auto ev=take(Tensor::allocate(DType::f32,{1,1,0,3}));
    const std::array b{InputBinding{x,xv.view()},InputBinding{wrong,wv.view()},InputBinding{mask,mv.view()},InputBinding{spatial_empty,ev.view()}};
    auto out=take(g.execute(b,std::array{r}));
    check(out[0].view(),{1,1,2,2},{5,6,8,9});
    auto seed=tensor_test::make({1,1,2,2},{4,8,12,16});
    auto vg=take(differentiate_seeded(g,b,r,seed.view(),std::array{x}));
    check(vg[0].view(),{1,1,3,3},{0,0,0,0,4,8,0,12,16});
    // Shared winning element receives all four output gradients.
    REQUIRE(write_f32(xv.view(),Shape{0,0,1,1},10));
    auto shared=take(g.execute(b,std::array{r}));
    check(shared[0].view(),{1,1,2,2},{10,10,10,10});
    auto sg=take(differentiate_seeded(g,b,r,seed.view(),std::array{x}));
    check(sg[0].view(),{1,1,3,3},{0,0,0,0,40,0,0,0,0});
    // First row-major maximum wins ties, including all-negative ties.
    for(std::size_t k=0;k<9;++k)
        REQUIRE(write_f32(xv.view(),index_from_linear({1,1,3,3},k),-3));
    auto tg=take(differentiate_seeded(g,b,r,seed.view(),std::array{x}));
    check(tg[0].view(),{1,1,3,3},{4,8,0,12,16,0,0,0,0});
    REQUIRE(write_f32(xv.view(),Shape{0,0,0,0},std::numeric_limits<float>::quiet_NaN()));
    auto nan=take(g.execute(b,std::array{r}));
    REQUIRE(std::isnan(take(read_f32(nan[0].view(),Shape{0,0,0,0}))));
    auto ng=differentiate_seeded(g,b,r,seed.view(),std::array{x});
    REQUIRE(!ng && ng.error().code==ErrorCode::unsupported);
    auto bad_seed=max_adaptive_pool2d_backward(xv.view(),wv.view(),2,2);
    REQUIRE(!bad_seed && bad_seed.error().code==ErrorCode::incompatible_shape);
    std::stop_source cancel;cancel.request_stop();
    auto stopped=max_adaptive_pool2d_backward(xv.view(),seed.view(),2,2,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);

    Graph up;
    auto a=take(up.input(DType::f32,{1,1,1,2}));
    GraphParameters ap;ap.adaptive_output_height=1;ap.adaptive_output_width=3;
    auto ar=take(up.operation(GraphOp::max_adaptive_pool2d,std::array{a},ap));
    auto av=tensor_test::make({1,1,1,2},{2,6});
    const std::array ab{InputBinding{a,av.view()}};
    auto ao=take(up.execute(ab,std::array{ar}));
    check(ao[0].view(),{1,1,1,3},{2,6,6});
    auto as=tensor_test::make({1,1,1,3},{1,4,5});
    auto ag=take(differentiate_seeded(up,ab,ar,as.view(),std::array{a}));
    check(ag[0].view(),{1,1,1,2},{1,9});
    Graph empty;
    auto ex=take(empty.input(DType::f32,{0,1,3,3}));
    auto er=take(empty.operation(GraphOp::max_adaptive_pool2d,std::array{ex},p));
    auto exv=take(Tensor::allocate(DType::f32,{0,1,3,3}));
    auto esv=take(Tensor::allocate(DType::f32,{0,1,2,2}));
    const std::array eb{InputBinding{ex,exv.view()}};
    auto eo=take(empty.execute(eb,std::array{er}));
    check(eo[0].view(),{0,1,2,2},{});
    auto eg=take(differentiate_seeded(empty,eb,er,esv.view(),std::array{ex}));
    check(eg[0].view(),{0,1,3,3},{});
}
