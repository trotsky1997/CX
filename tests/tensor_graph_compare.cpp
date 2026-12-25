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
    for (auto e:expected) {
        auto offset=take(locate(v.layout,index_from_linear(shape,i++),v.storage.size()));
        REQUIRE(std::to_integer<unsigned>(v.storage[offset])==e);
    }
}
void check_f32(TensorView v, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for (auto e:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==e);
}
int main() {
    Graph graph;
    const auto x=take(graph.input(DType::f32,{2,1}));
    const auto y=take(graph.input(DType::f32,{1,3}));
    const auto yes=take(graph.input(DType::f32,{1,3}));
    const auto no=take(graph.input(DType::f32,{}));
    const auto invalid_dtype=take(graph.input(DType::u8,{1,3}));
    const auto invalid_shape=take(graph.input(DType::f32,{3,2}));
    const auto before=graph.nodes().size();
    const std::array ops{GraphOp::eq,GraphOp::ne,GraphOp::lt,GraphOp::le,GraphOp::gt,GraphOp::ge};
    for(auto op:ops) {
        auto wrong_dtype=graph.operation(op,std::array{x,invalid_dtype});
        REQUIRE(!wrong_dtype && wrong_dtype.error().code==ErrorCode::dtype);
        auto wrong_shape=graph.operation(op,std::array{x,invalid_shape});
        REQUIRE(!wrong_shape && wrong_shape.error().code==ErrorCode::incompatible_shape);
        REQUIRE(!graph.operation(op,std::array{x}));
        REQUIRE(graph.nodes().size()==before);
    }
    std::array<NodeId,6> masks{};
    for(std::size_t i=0;i<ops.size();++i) {
        masks[i]=take(graph.operation(ops[i],std::array{x,y}));
        REQUIRE(graph.nodes()[masks[i]].shape==Shape({2,3}) && graph.nodes()[masks[i]].dtype==DType::u8);
    }
    const auto out=take(graph.operation(GraphOp::where,std::array{masks[2],yes,no}));
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    auto xv=tensor_test::make({2,1},{2,nan});
    auto yv=tensor_test::make({1,3},{1,2,3});
    auto yest=tensor_test::make({1,3},{10,20,30});
    auto notensor=tensor_test::make({}, {5});
    const std::array bindings{InputBinding{x,xv.view()},InputBinding{y,yv.view()},InputBinding{yes,yest.view()},InputBinding{no,notensor.view()}};
    auto result=take(graph.execute(bindings,masks));
    check_mask(result[0].view(),{2,3},{0,1,0,0,0,0});
    check_mask(result[1].view(),{2,3},{1,0,1,1,1,1});
    check_mask(result[2].view(),{2,3},{0,0,1,0,0,0});
    check_mask(result[3].view(),{2,3},{0,1,1,0,0,0});
    check_mask(result[4].view(),{2,3},{1,0,0,0,0,0});
    check_mask(result[5].view(),{2,3},{1,1,0,0,0,0});
    auto forward=take(graph.execute(bindings,std::array{out}));
    check_f32(forward[0].view(),{2,3},{5,5,30,5,5,5});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto grad=take(differentiate_seeded(graph,bindings,out,seed.view(),std::array{x,y,yes,no}));
    check_f32(grad[0].view(),{2,1},{0,0});
    check_f32(grad[1].view(),{1,3},{0,0,0});
    check_f32(grad[2].view(),{1,3},{0,0,3});
    check_f32(grad[3].view(),{},{18});
    auto mask_gradient=differentiate_seeded(graph,bindings,out,seed.view(),std::array{masks[2]});
    REQUIRE(!mask_gradient && mask_gradient.error().code==ErrorCode::dtype);
    Graph empty;
    auto a=take(empty.constant(take(Tensor::allocate(DType::f32,{0,3}))));
    auto b=take(empty.constant(tensor_test::make({}, {2})));
    auto eq=take(empty.operation(GraphOp::eq,std::array{a,b}));
    auto v=take(empty.execute({},std::array{eq}));
    check_mask(v[0].view(),{0,3},{});
}
