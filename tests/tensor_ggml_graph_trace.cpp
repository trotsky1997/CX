// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_graph_bridge.hpp>
#include <array>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <stop_token>
using namespace cx::tensor;
struct ggml_tensor;
static std::stop_source* stop_at_read=nullptr;
static unsigned reads=0, trigger=0;
extern "C" void __real_ggml_backend_tensor_get(const ggml_tensor*,void*,std::size_t,std::size_t);
extern "C" void __wrap_ggml_backend_tensor_get(const ggml_tensor* t,void* data,std::size_t off,std::size_t size) {
    __real_ggml_backend_tensor_get(t,data,off,size);
    if(++reads==trigger&&stop_at_read)stop_at_read->request_stop();
}
int main(){
    Graph graph;
    auto a=graph.input(DType::f32,{2}), b=graph.input(DType::f32,{2}); assert(a&&b);
    std::array<NodeId,2> inputs{*a,*b};
    std::array<NodeId,4> out; std::size_t i=0;
    for(auto op:{GraphOp::add,GraphOp::sub,GraphOp::mul,GraphOp::div}) {
        auto id=graph.operation(op,inputs);assert(id);out[i++]=*id;
    }
    auto x=Tensor::allocate(DType::f32,{2}),y=Tensor::allocate(DType::f32,{2});assert(x&&y);
    for(std::size_t j=0;j<2;++j){assert(write_f32(x->view(),Shape{j},6+j*2)); assert(write_f32(y->view(),Shape{j},2));}
    const std::array<InputBinding,2> bindings{{{*a,x->view()},{*b,y->view()}}};
    for(auto count:{1u,4u}){
        std::stop_source stop;reads=0;trigger=count;stop_at_read=&stop;
        auto result=ggml_graph_execute(graph,bindings,out,{},stop.get_token());stop_at_read=nullptr;
        assert(!result&&result.error().code==ErrorCode::cancelled&&reads==count);
    }
    reads=0;auto result=ggml_graph_execute(graph,bindings,out);assert(result&&result->size()==4 && reads==4);
    std::ranges::fill(x->view().storage,std::byte{}); std::ranges::fill(y->view().storage,std::byte{});
    const std::array<std::array<float,2>,4> expected{{{8,10},{4,6},{12,16},{3,4}}};
    for(std::size_t n=0;n<4;++n)for(std::size_t j=0;j<2;++j)
        assert(*read_f32((*result)[n].view(),Shape{j})==expected[n][j]);
    std::puts("ggml graph: cancelled-download=1,4 retry-downloads=4 owned-values=8");
}
