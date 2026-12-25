// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
int main(){
    auto w=tensor_test::make({}, {2}),bias=tensor_test::make({}, {1});
    std::vector<MomentumSGD> states;
    states.push_back(take(MomentumSGD::create(w.view(),.1f,0)));states.push_back(take(MomentumSGD::create(bias.view(),.1f,0)));
    auto sched=OptimizerSchedule::constant(.1f);
    auto group=take(ScheduledMomentumSGDGroup::from_optimizers(std::move(states),sched));
    const std::array<checkpoint::NamedTensorView,2> views{{{"weight",w.view()},{"bias",bias.view()}}};
    WeightedGradientAccumulator empty;auto image=take(tc::save_accumulated_momentum_group(group,views,empty));
    const std::array reverse{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    auto state=take(tc::load_accumulated_momentum_group(image.bytes(),reverse,sched));
    Graph graph;auto x=take(graph.input(DType::f32,{})),y=take(graph.input(DType::f32,{})),wi=take(graph.input(DType::f32,{})),bi=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{wi,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,bi}));
    auto diff=take(graph.operation(GraphOp::sub,std::array{pred,y})),loss=take(graph.operation(GraphOp::mul,std::array{diff,diff}));
    const std::array mappings{NamedParameterNode{"weight",wi},NamedParameterNode{"bias",bi}};
    auto x1=tensor_test::make({}, {1}),x2=tensor_test::make({}, {2}),y1=tensor_test::make({}, {2}),y2=tensor_test::make({}, {5});
    const std::array batch1{InputBinding{x,x1.view()},InputBinding{y,y1.view()}},batch2{InputBinding{x,x2.view()},InputBinding{y,y2.view()}};
    REQUIRE(accumulate_named_graph(state,graph,mappings,batch1,loss,1));
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1 && state.optimizer.step_count()==0);
    const auto owned_w=scalar(state.parameters[1].tensor.view()),owned_b=scalar(state.parameters[0].tensor.view());
    const std::array bad_bindings{batch2[0],batch2[1],InputBinding{wi,bias.view()}};
    REQUIRE(!accumulate_named_graph(state,graph,mappings,bad_bindings,loss,3));
    const std::array wrong{NamedParameterNode{"weight",wi},NamedParameterNode{"bias",wi}};
    REQUIRE(!accumulate_named_graph(state,graph,wrong,batch2,loss,3));
    std::stop_source cancel;cancel.request_stop();
    REQUIRE(!accumulate_named_graph(state,graph,mappings,batch2,loss,3,cancel.get_token()));
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    REQUIRE(accumulate_named_graph(state,graph,mappings,batch2,loss,3));
    const auto means=take(state.accumulator.mean());
    REQUIRE(scalar(means[0].view())==.5f && scalar(means[1].view())==.5f);
    auto stopped=apply_named_accumulated_gradients(state,{},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==2 && state.accumulator.total_weight()==4);
    REQUIRE(scalar(state.parameters[0].tensor.view())==owned_b && scalar(state.parameters[1].tensor.view())==owned_w);
    auto receipt=take(apply_named_accumulated_gradients(state));
    REQUIRE(receipt.completed_steps==1 && receipt.microbatches==2 && receipt.total_weight==4);
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && scalar(state.parameters[0].tensor.view())==.95f && scalar(state.parameters[1].tensor.view())==1.95f);
    REQUIRE(accumulate_named_graph(state,graph,mappings,batch1,loss,1));
    REQUIRE(std::abs(scalar(take(state.accumulator.mean())[0].view())-1.8f)<1e-6f);
    const std::array<checkpoint::NamedTensorView,2> next{{{"bias",state.parameters[0].tensor.view()},{"weight",state.parameters[1].tensor.view()}}};
    auto resumed_image=take(tc::save_accumulated_momentum_group(state.optimizer,next,state.accumulator));
    auto resumed=take(tc::load_accumulated_momentum_group(resumed_image.bytes(),reverse,sched));
    auto next_receipt=take(apply_named_accumulated_gradients(state)),other=take(apply_named_accumulated_gradients(resumed));
    REQUIRE(next_receipt.completed_steps==2 && other.completed_steps==2 && scalar(state.parameters[0].tensor.view())==scalar(resumed.parameters[0].tensor.view()) && scalar(state.parameters[1].tensor.view())==scalar(resumed.parameters[1].tensor.view()));
}
