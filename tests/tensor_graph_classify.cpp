// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check_mask(TensorView v, const Shape& shape, std::initializer_list<unsigned> expected) {
    REQUIRE(v.dtype()==DType::u8 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) {
        auto pos=take(locate(v.layout,index_from_linear(shape,i++),v.storage.size()));
        REQUIRE(std::to_integer<unsigned>(v.storage[pos])==e);
    }
}
void check_float(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(auto e:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph graph;
    const auto x=take(graph.input(DType::f32,{2,3}));
    const auto fallback=take(graph.input(DType::f32,{}));
    const auto u8=take(graph.input(DType::u8,{}));
    const auto before=graph.nodes().size();
    for(auto op:std::array{GraphOp::isfinite,GraphOp::isnan}) {
        auto bad=graph.operation(op,std::array{u8});
        REQUIRE(!bad && bad.error().code==ErrorCode::dtype);
        REQUIRE(!graph.operation(op,std::array{x,fallback}));
        REQUIRE(!graph.operation(op,std::span<const NodeId>{}));
        REQUIRE(graph.nodes().size()==before);
    }
    const auto finite=take(graph.operation(GraphOp::isfinite,std::array{x}));
    const auto isn=take(graph.operation(GraphOp::isnan,std::array{x}));
    for(auto id:std::array{finite,isn})
        REQUIRE(graph.nodes()[id].dtype==DType::u8 && graph.nodes()[id].shape==Shape({2,3}));
    const auto out=take(graph.operation(GraphOp::where,std::array{finite,x,fallback}));
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    const auto inf=std::numeric_limits<float>::infinity();
    auto xv=tensor_test::make({2,3},{0,-2,nan,inf,-inf,4});
    auto fv=tensor_test::make({}, {7});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{fallback,fv.view()}};
    auto values=take(graph.execute(bindings,std::array{finite,isn,out}));
    check_mask(values[0].view(),{2,3},{1,1,0,0,0,1});
    check_mask(values[1].view(),{2,3},{0,0,1,0,0,0});
    check_float(values[2].view(),{2,3},{0,-2,7,7,7,4});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto gradients=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{x,fallback}));
    check_float(gradients[0].view(),{2,3},{1,2,0,0,0,6});
    check_float(gradients[1].view(),{},{12});
    auto mask_grad=differentiate_seeded(graph,bindings,out,seed.view(),std::array{finite});
    REQUIRE(!mask_grad && mask_grad.error().code==ErrorCode::dtype);
    Graph edges;
    auto scalar=take(edges.constant(tensor_test::make({}, {nan})));
    auto empty=take(edges.constant(take(Tensor::allocate(DType::f32,{0,3}))));
    auto sm=take(edges.operation(GraphOp::isnan,std::array{scalar}));
    auto em=take(edges.operation(GraphOp::isfinite,std::array{empty}));
    auto ev=take(edges.execute({},std::array{sm,em}));
    check_mask(ev[0].view(),{},{1});
    check_mask(ev[1].view(),{0,3},{});
}
