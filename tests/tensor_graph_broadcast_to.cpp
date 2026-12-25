// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i=0;
    for(float n:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++))) == n);
}
int main() {
    Graph graph;
    const auto x=take(graph.input(DType::f32,{1,2}));
    const auto integer=take(graph.input(DType::i32,{1,2}));
    const auto before=graph.nodes().size();
    GraphParameters p; p.broadcast_target={2};
    auto reduced=graph.operation(GraphOp::broadcast_to,std::array{x},p);
    REQUIRE(!reduced && reduced.error().code==ErrorCode::incompatible_shape);
    p.broadcast_target={2,3};
    auto mismatch=graph.operation(GraphOp::broadcast_to,std::array{x},p);
    REQUIRE(!mismatch && mismatch.error().code==ErrorCode::incompatible_shape);
    p.broadcast_target={3,2};
    auto typed=graph.operation(GraphOp::broadcast_to,std::array{integer},p);
    REQUIRE(!typed && typed.error().code==ErrorCode::dtype && graph.nodes().size()==before);
    auto y=take(graph.operation(GraphOp::broadcast_to,std::array{x},p));
    REQUIRE(graph.nodes()[y].shape==Shape({3,2}));
    auto xv=tensor_test::make({1,2},{1,2});
    const std::array bindings{InputBinding{x,xv.view()}};
    auto forward=take(graph.execute(bindings,std::array{y,y}));
    check(forward[0].view(),{3,2},{1,2,1,2,1,2});
    REQUIRE(write_f32(forward[0].view(), Shape{0,0}, 9));
    REQUIRE(tensor_test::at(forward[1].view(),{0,0})==1);
    auto seed=tensor_test::make({3,2},{1,2,3,4,5,6});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x}));
    check(grad[0].view(),{1,2},{9,12});
    // F32 in-place accumulation would lose the residuals between opposing
    // large terms. Preserve them just as the forward CPU sum does.
    auto cancelling=tensor_test::make({3,2},{1e10f,-1e10f,1,2,-1e10f,1e10f});
    auto precise=take(differentiate_seeded(graph,bindings,y,cancelling.view(),std::array{x}));
    check(precise[0].view(),{1,2},{1,2});
    p.broadcast_target={0,2};
    auto empty=take(graph.operation(GraphOp::broadcast_to,std::array{x},p));
    auto ef=take(graph.execute(bindings,std::array{empty}));
    check(ef[0].view(),{0,2},{});
    auto es=take(Tensor::allocate(DType::f32,{0,2}));
    auto eg=take(differentiate_seeded(graph,bindings,empty,es.view(),std::array{x}));
    check(eg[0].view(),{1,2},{0,0});

    Graph scalar;
    auto a=take(scalar.input(DType::f32,{}));
    p.broadcast_target={2,2};
    auto s=take(scalar.operation(GraphOp::broadcast_to,std::array{a},p));
    auto loss=take(scalar.operation(GraphOp::sum,std::array{s}));
    auto av=tensor_test::make({}, {7});
    const std::array sb{InputBinding{a,av.view()}};
    auto sf=take(scalar.execute(sb,std::array{s}));
    check(sf[0].view(),{2,2},{7,7,7,7});
    auto sg=take(differentiate(scalar,sb,loss,std::array{a}));
    check(sg[0].view(),{},{4});
    auto precise_seed=tensor_test::make({2,2},{1e10f,3,-1e10f,0});
    auto precise_scalar=take(differentiate_seeded(scalar,sb,s,precise_seed.view(),std::array{a}));
    check(precise_scalar[0].view(),{},{3});
}
