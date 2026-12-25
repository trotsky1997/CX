// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
int main(){
    std::vector<checkpoint::NamedTensor> params;params.emplace_back("weight",tensor_test::make({}, {2}));params.emplace_back("bias",tensor_test::make({}, {1}));
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    auto state=take(create_named_momentum_training(std::move(params),cfg,OptimizerSchedule::constant(.1f)));
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto x1=tensor_test::make({}, {1}),x2=tensor_test::make({}, {2}),seed=tensor_test::make({}, {2});
    const std::array nodes{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    const std::array one{InputBinding{x,x1.view()}},two{InputBinding{x,x2.view()}};
    REQUIRE(accumulate_named_graph(state,graph,nodes,one,loss,1));
    const std::array valid{NamedGraphMicrobatch{two,loss,2},NamedGraphMicrobatch{one,pred,1,seed.view()}};
    const std::array malformed{valid[0],NamedGraphMicrobatch{one,pred,0,seed.view()}};
    auto fault=run_named_training_step(state,graph,nodes,malformed);REQUIRE(!fault);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    auto unchanged=take(state.accumulator.mean());REQUIRE(scalar(unchanged[0].view())==6 && scalar(unchanged[1].view())==6);
    REQUIRE(scalar(state.parameters[0].tensor.view())==1 && scalar(state.parameters[1].tensor.view())==2);
    auto clip_fault=run_named_training_step(state,graph,nodes,valid,-1.0);REQUIRE(!clip_fault);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    REQUIRE(scalar(state.optimizer.optimizers()[0].velocity())==0);
    std::stop_source stop;stop.request_stop();auto cancelled=run_named_training_step(state,graph,nodes,valid,{},stop.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(!run_named_training_step(state,graph,nodes,std::span<const NamedGraphMicrobatch>{}));
    auto report=take(run_named_training_step(state,graph,nodes,valid));
    REQUIRE(report.completed_steps==1 && report.microbatches==3 && report.total_weight==4);
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && state.accumulator.total_weight()==0);
    REQUIRE(scalar(state.optimizer.optimizers()[0].velocity())==7 && scalar(state.optimizer.optimizers()[1].velocity())==12);
    REQUIRE(std::abs(scalar(state.parameters[0].tensor.view())-.3f)<1e-6f && std::abs(scalar(state.parameters[1].tensor.view())-.8f)<1e-6f);
    auto next=take(run_named_training_step(state,graph,nodes,std::array{NamedGraphMicrobatch{one,loss,1}},1.0));
    REQUIRE(next.completed_steps==2 && next.microbatches==1 && next.total_weight==1 && next.pre_clip_norm && next.clip_scale<1);
}
