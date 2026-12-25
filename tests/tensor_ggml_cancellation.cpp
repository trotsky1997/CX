// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_graph_bridge.hpp>
#include <array>
#include <cassert>
#include <utility>
using namespace cx::tensor;
int main() {
    Graph graph;
    const auto input=graph.input(DType::f32,{1});
    assert(input);
    auto data=Tensor::allocate(DType::f32,{1});
    assert(data);
    assert(write_f32(data->view(),std::array<std::size_t,1>{0},1.5f));
    const std::array<InputBinding,1> bindings{{{*input,std::as_const(*data).view()}}};
    const std::array<NodeId,1> outputs{*input};
    std::stop_source stopped;
    stopped.request_stop();
    const auto cpu=graph.execute(bindings,outputs,stopped.get_token());
    assert(!cpu && cpu.error().code==ErrorCode::cancelled);
    GgmlGraphOptions options;
    for(auto policy:{GgmlFallback::disabled,GgmlFallback::cpu}) {
        options.fallback=policy;
        for(const auto selected:{std::span<const NodeId>{outputs},std::span<const NodeId>{}}) {
            const auto result=ggml_graph_execute(graph,bindings,selected,options,stopped.get_token());
            assert(!result && result.error().code==ErrorCode::cancelled);
            assert(result.error().message=="graph execution cancelled");
        }
    }
    options.threads=0;
    const auto stopped_invalid=ggml_graph_execute(graph,bindings,outputs,options,stopped.get_token());
    assert(!stopped_invalid && stopped_invalid.error().code==ErrorCode::cancelled);
    const auto invalid=ggml_graph_execute(graph,bindings,outputs,options);
    assert(!invalid && invalid.error().code==ErrorCode::invalid_data);
    options.threads=1;
    const auto live=ggml_graph_execute(graph,bindings,outputs,options);
    assert(live && live->size()==1);
    const auto value=read_f32(std::as_const(live->front()).view(),std::array<std::size_t,1>{0});
    assert(value && *value==1.5f);
    if(!ggml_graph_bridge_available()) {
        options.fallback=GgmlFallback::disabled;
        const auto unavailable=ggml_graph_execute(graph,bindings,outputs,options);
        assert(!unavailable && unavailable.error().code==ErrorCode::device);
    }
}
