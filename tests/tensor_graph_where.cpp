// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(float value:expected) {
        auto actual=take(read_f32(v,index_from_linear(shape,i++)));
        if(std::isnan(value)) REQUIRE(std::isnan(actual));
        else REQUIRE(actual==value);
    }
}
int main() {
    Graph graph;
    auto mask=take(graph.input(DType::u8,{2,1}));
    auto yes=take(graph.input(DType::f32,{1,3}));
    auto no=take(graph.input(DType::f32,{}));
    auto integer=take(graph.input(DType::i32,{1,3}));
    auto mismatch=take(graph.input(DType::f32,{2,2}));
    const auto before=graph.nodes().size();
    auto bad_mask=graph.operation(GraphOp::where,std::array{yes,yes,no});
    REQUIRE(!bad_mask && bad_mask.error().code==ErrorCode::dtype);
    auto bad_branch=graph.operation(GraphOp::where,std::array{mask,integer,no});
    REQUIRE(!bad_branch && bad_branch.error().code==ErrorCode::dtype);
    auto bad_shape=graph.operation(GraphOp::where,std::array{mask,yes,mismatch});
    REQUIRE(!bad_shape && bad_shape.error().code==ErrorCode::incompatible_shape);
    REQUIRE(!graph.operation(GraphOp::where,std::array{mask,yes}) && graph.nodes().size()==before);
    auto out=take(graph.operation(GraphOp::where,std::array{mask,yes,no}));
    REQUIRE(graph.nodes()[out].shape==Shape({2,3}));
    auto mv=take(Tensor::allocate(DType::u8,{2,1}));
    mv.view().storage[0]=std::byte{0}; mv.view().storage[1]=std::byte{2};
    auto yv=tensor_test::make({1,3},{10,20,30});
    auto nv=tensor_test::make({}, {5});
    const std::array bindings{InputBinding{mask,mv.view()},InputBinding{yes,yv.view()},InputBinding{no,nv.view()}};
    auto fwd=take(graph.execute(bindings,std::array{out}));
    check(fwd[0].view(),{2,3},{5,5,5,10,20,30});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto g=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{yes,no}));
    check(g[0].view(),{1,3},{4,5,6});
    check(g[1].view(),{},{6});
    auto mask_grad=differentiate_seeded(graph,bindings,out,seed.view(),std::array{mask});
    REQUIRE(!mask_grad && mask_grad.error().code==ErrorCode::dtype);

    const auto nan=std::numeric_limits<float>::quiet_NaN();
    REQUIRE(write_f32(seed.view(),Shape{1,0},nan));
    auto ng=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{yes,no}));
    check(ng[0].view(),{1,3},{nan,5,6});
    check(ng[1].view(),{},{6});

    auto alias=take(graph.operation(GraphOp::where,std::array{mask,yes,yes}));
    auto ordinary=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto ag=take(differentiate_seeded(graph,bindings,alias,ordinary.view(),std::array{yes}));
    check(ag[0].view(),{1,3},{5,7,9});
}
