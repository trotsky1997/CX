// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> expected) {
    REQUIRE(v.shape()==shape && elements(shape).value()==expected.size());
    std::size_t i=0;
    for(float value:expected) REQUIRE(take(read_f32(v,index_from_linear(shape,i++)))==value);
}
int main() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,4}));
    const auto before=graph.nodes().size();
    GraphParameters p;
    REQUIRE(!graph.operation(GraphOp::gather,std::array{x},p));
    p.axis=1; p.gather_indices_shape={3}; p.selected_indices={0,1,2};
    auto rank=graph.operation(GraphOp::gather,std::array{x},p);
    REQUIRE(!rank && rank.error().code==ErrorCode::incompatible_shape);
    p.gather_indices_shape={2,2};
    auto count=graph.operation(GraphOp::gather,std::array{x},p);
    REQUIRE(!count && count.error().code==ErrorCode::invalid_data);
    p.gather_indices_shape={3,1};
    auto extent=graph.operation(GraphOp::gather,std::array{x},p);
    REQUIRE(!extent && extent.error().code==ErrorCode::incompatible_shape);
    p.gather_indices_shape={2,1}; p.selected_indices={-1,0};
    auto negative=graph.operation(GraphOp::gather,std::array{x},p);
    REQUIRE(!negative && negative.error().code==ErrorCode::index);
    p.selected_indices={0,4};
    auto beyond=graph.operation(GraphOp::gather,std::array{x},p);
    REQUIRE(!beyond && beyond.error().code==ErrorCode::index && graph.nodes().size()==before);

    p.gather_indices_shape={2,3}; p.selected_indices={3,1,3,0,2,2};
    auto y=take(graph.operation(GraphOp::gather,std::array{x},p));
    REQUIRE(graph.nodes()[y].shape == Shape({2,3}));
    auto xv=tensor_test::make({2,4},{1,2,3,4,5,6,7,8});
    const std::array bindings{InputBinding{x,xv.view()}};
    // The gathered index list and shape are owned by the graph node.
    p.gather_indices_shape={1,2}; p.selected_indices={2,0};
    auto subset=take(graph.operation(GraphOp::gather,std::array{x},p));
    auto fwd=take(graph.execute(bindings,std::array{y,subset}));
    check(fwd[0].view(),{2,3},{4,2,4,5,7,7});
    check(fwd[1].view(),{1,2},{3,1});
    auto seed=tensor_test::make({2,3},{1,2,3,4,5,6});
    auto grad=take(differentiate_seeded(graph,bindings,y,seed.view(),std::array{x}));
    check(grad[0].view(),{2,4},{0,2,0,4,4,0,11,0});
    auto ss=tensor_test::make({1,2},{7,9});
    auto sg=take(differentiate_seeded(graph,bindings,subset,ss.view(),std::array{x}));
    check(sg[0].view(),{2,4},{9,0,7,0,0,0,0,0});

    // Distinct per-row targets and opposing large values must preserve the
    // small residual for each original coordinate.
    p.gather_indices_shape={2,3}; p.selected_indices={1,1,1,2,2,2};
    auto repeated=take(graph.operation(GraphOp::gather,std::array{x},p));
    auto precise_seed=tensor_test::make({2,3},{1e10f,1,-1e10f,-1e10f,2,1e10f});
    auto precise=take(differentiate_seeded(graph,bindings,repeated,precise_seed.view(),std::array{x}));
    check(precise[0].view(),{2,4},{0,1,0,0,0,0,2,0});

    p.gather_indices_shape={2,0}; p.selected_indices={};
    auto empty=take(graph.operation(GraphOp::gather,std::array{x},p));
    auto ef=take(graph.execute(bindings,std::array{empty}));
    check(ef[0].view(),{2,0},{});
    auto es=take(Tensor::allocate(DType::f32,{2,0}));
    auto eg=take(differentiate_seeded(graph,bindings,empty,es.view(),std::array{x}));
    check(eg[0].view(),{2,4},{0,0,0,0,0,0,0,0});
}
