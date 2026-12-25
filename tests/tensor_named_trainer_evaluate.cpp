// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
int main(){
    std::vector<checkpoint::NamedTensor> params;
    params.emplace_back("weight",tensor_test::make({}, {2}));params.emplace_back("bias",tensor_test::make({}, {1}));
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    auto state=take(create_named_momentum_training(std::move(params),cfg,OptimizerSchedule::constant(.1f)));
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto xv=tensor_test::make({}, {1});
    const std::array inputs{InputBinding{x,xv.view()}};
    const std::array nodes{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    const std::array outputs{pred,loss};
    REQUIRE(accumulate_named_graph(state,graph,nodes,inputs,loss,3));
    auto result=take(evaluate_named_graph(std::as_const(state),graph,nodes,inputs,outputs));
    REQUIRE(scalar(result[0].view())==3 && scalar(result[1].view())==9);
    auto grad=take(state.accumulator.mean());REQUIRE(scalar(grad[0].view())==6 && scalar(grad[1].view())==6);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==3);
    REQUIRE(scalar(state.optimizer.optimizers()[0].velocity())==0);
    const std::array invalid{InputBinding{x,xv.view()},InputBinding{w,xv.view()}};
    REQUIRE(!evaluate_named_graph(state,graph,nodes,invalid,outputs));
    REQUIRE(!evaluate_named_graph(state,graph,nodes,inputs,std::array<NodeId,1>{9999}));
    std::stop_source cancel;cancel.request_stop();
    auto stopped=evaluate_named_graph(state,graph,nodes,inputs,outputs,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==3);
    auto unchanged=take(state.accumulator.mean());REQUIRE(scalar(unchanged[0].view())==6 && scalar(unchanged[1].view())==6);
    REQUIRE(take(apply_named_accumulated_gradients(state)).completed_steps==1);
    auto updated=take(evaluate_named_graph(state,graph,nodes,inputs,outputs));
    REQUIRE(std::abs(scalar(updated[0].view())-1.8f)<1e-6f && std::abs(scalar(updated[1].view())-3.24f)<1e-6f);
    REQUIRE(scalar(result[0].view())==3 && scalar(result[1].view())==9);
    REQUIRE(write_f32(updated[0].view(),{},123));
    auto again=take(evaluate_named_graph(state,graph,nodes,inputs,std::array{pred}));
    REQUIRE(std::abs(scalar(again[0].view())-1.8f)<1e-6f && state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && state.accumulator.total_weight()==0);
}
