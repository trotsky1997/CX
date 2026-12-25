// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i=0;
    for (auto n:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++))) == n);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,3}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    auto absent=graph.operation(GraphOp::repeat_interleave,std::array{x},p);
    REQUIRE(!absent && absent.error().code==ErrorCode::invalid_axis);
    p.axis=1; p.repeat_counts={1,2};
    auto mismatch=graph.operation(GraphOp::repeat_interleave,std::array{x},p);
    REQUIRE(!mismatch && mismatch.error().code==ErrorCode::incompatible_shape);
    p.repeat_counts={(std::numeric_limits<std::size_t>::max)(),1,0};
    auto overflow=graph.operation(GraphOp::repeat_interleave,std::array{x},p);
    REQUIRE(!overflow && overflow.error().code==ErrorCode::overflow && graph.nodes().size()==before);
    p.repeat_counts={2,0,3};
    auto y=take(graph.operation(GraphOp::repeat_interleave,std::array{x},p));
    REQUIRE(graph.nodes()[y].shape==Shape({2,5}));
    auto xv=tensor_test::make({2,3},{1,2,3,4,5,6});
    const std::array bindings{InputBinding{x,xv.view()}};
    auto forward=take(graph.execute(bindings,std::array{y}));
    check(forward[0].view(),{2,5},{1,1,3,3,3,4,4,6,6,6});
    auto seed=tensor_test::make({2,5},{1,2,3,4,5,6,7,8,9,10});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x}));
    check(grad[0].view(),{2,3},{3,0,12,13,0,27});

    p.repeat_counts={0,0,0};
    auto empty=take(graph.operation(GraphOp::repeat_interleave,std::array{x},p));
    auto empty_seed=take(Tensor::allocate(DType::f32,{2,0}));
    auto ef=take(graph.execute(bindings,std::array{empty}));
    check(ef[0].view(),{2,0},{});
    auto eg=take(differentiate_seeded(graph,bindings,empty,empty_seed.view(),std::array{x}));
    check(eg[0].view(),{2,3},{0,0,0,0,0,0});

    Graph zero;
    auto z=take(zero.input(DType::f32,{0,2}));
    p.axis=0; p.repeat_counts={};
    auto zz=take(zero.operation(GraphOp::repeat_interleave,std::array{z},p));
    auto zv=take(Tensor::allocate(DType::f32,{0,2}));
    const std::array zb{InputBinding{z,zv.view()}};
    auto zf=take(zero.execute(zb,std::array{zz}));
    check(zf[0].view(),{0,2},{});
    auto zg=take(differentiate_seeded(zero,zb,zz,zv.view(),std::array{z}));
    check(zg[0].view(),{0,2},{});
}
