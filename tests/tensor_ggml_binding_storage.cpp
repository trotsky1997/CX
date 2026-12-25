// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_graph_bridge.hpp>
#include <array>
#include <cassert>
#include <utility>
using namespace cx::tensor;
int main() {
    Graph graph;
    const auto input=graph.input(DType::f32,{2});
    assert(input);
    auto data=Tensor::allocate(DType::f32,{2});
    assert(data);
    assert(write_f32(data->view(),std::array<std::size_t,1>{0},2.0f));
    assert(write_f32(data->view(),std::array<std::size_t,1>{1},-3.0f));
    const auto valid=std::as_const(*data).view();
    const TensorView truncated{valid.layout,valid.storage.first(1)};
    const std::array<InputBinding,1> good{{{*input,valid}}};
    const std::array<InputBinding,1> bad{{{*input,truncated}}};
    const std::array<NodeId,1> outputs{*input};
    GgmlGraphOptions options;
    for(const auto fallback : {GgmlFallback::disabled,GgmlFallback::cpu}) {
        options.fallback=fallback;
        for(const auto requested : {std::span<const NodeId>{outputs},std::span<const NodeId>{}}) {
            const auto rejected=ggml_graph_execute(graph,bad,requested,options);
            assert(!rejected && rejected.error().code==ErrorCode::bounds);
            assert(rejected.error().message=="Tensor layout exceeds borrowed storage");
        }
    }
    options.fallback=GgmlFallback::cpu;
    auto actual=ggml_graph_execute(graph,good,outputs,options);
    assert(actual && actual->size()==1);
    const auto view=std::as_const(actual->front()).view();
    const auto a=read_f32(view,std::array<std::size_t,1>{0});
    const auto b=read_f32(view,std::array<std::size_t,1>{1});
    assert(a && b && *a==2.0f && *b==-3.0f);
    const auto empty=ggml_graph_execute(graph,good,{},options);
    assert(empty && empty->empty());
    if(!ggml_graph_bridge_available()) {
        options.fallback=GgmlFallback::disabled;
        const auto native=ggml_graph_execute(graph,good,outputs,options);
        assert(!native && native.error().code==ErrorCode::device);
        assert(native.error().message=="ggml backend support is not enabled");
    }
}
