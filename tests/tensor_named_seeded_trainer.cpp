// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
int main(){
    std::vector<checkpoint::NamedTensor> parameters;
    parameters.emplace_back("weight",tensor_test::make({}, {2}));parameters.emplace_back("bias",tensor_test::make({}, {1}));
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    auto state=take(create_named_momentum_training(std::move(parameters),cfg,OptimizerSchedule::constant(.1f)));
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{2}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),out=take(graph.operation(GraphOp::add,std::array{prod,b}));
    const std::array mapping{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    auto x1=tensor_test::make({2},{1,2}),x2=tensor_test::make({2},{3,4}),s1=tensor_test::make({2},{2,-1}),s2=tensor_test::make({2},{1,2}),bad=tensor_test::make({}, {1});
    const std::array batch1{InputBinding{x,x1.view()}},batch2{InputBinding{x,x2.view()}};
    REQUIRE(!accumulate_named_graph(state,graph,mapping,batch1,out,1));
    REQUIRE(state.accumulator.microbatches()==0);
    REQUIRE(accumulate_named_graph_seeded(state,graph,mapping,batch1,out,s1.view(),1));
    auto means=take(state.accumulator.mean());REQUIRE(scalar(means[0].view())==1 && scalar(means[1].view())==0);
    auto f64=take(Tensor::allocate(DType::f64,{2}));
    REQUIRE(!accumulate_named_graph_seeded(state,graph,mapping,batch2,out,f64.view(),3));
    REQUIRE(!accumulate_named_graph_seeded(state,graph,mapping,batch2,out,bad.view(),3));
    const std::array override_input{InputBinding{x,x2.view()},InputBinding{w,bad.view()}};
    REQUIRE(!accumulate_named_graph_seeded(state,graph,mapping,override_input,out,s2.view(),3));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=accumulate_named_graph_seeded(state,graph,mapping,batch2,out,s2.view(),3,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1 && state.optimizer.step_count()==0);
    auto unchanged=take(state.accumulator.mean());REQUIRE(scalar(unchanged[0].view())==1 && scalar(unchanged[1].view())==0);
    REQUIRE(accumulate_named_graph_seeded(state,graph,mapping,batch2,out,s2.view(),3));
    means=take(state.accumulator.mean());REQUIRE(scalar(means[0].view())==2.5f && scalar(means[1].view())==8.25f);
    auto receipt=take(apply_named_accumulated_gradients(state));
    REQUIRE(receipt.completed_steps==1 && receipt.microbatches==2 && receipt.total_weight==4);
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && state.accumulator.total_weight()==0);
    REQUIRE(std::abs(scalar(state.parameters[0].tensor.view())-.75f)<1e-6f && std::abs(scalar(state.parameters[1].tensor.view())-1.175f)<1e-6f);
    REQUIRE(scalar(state.optimizer.optimizers()[0].velocity())==2.5f && scalar(state.optimizer.optimizers()[1].velocity())==8.25f);
}
