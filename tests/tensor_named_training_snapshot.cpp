// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
std::vector<checkpoint::NamedTensor> parameters(){std::vector<checkpoint::NamedTensor> p;p.emplace_back("weight",tensor_test::make({}, {2}));p.emplace_back("bias",tensor_test::make({}, {1}));return p;}
template<class State,class Loader>
void run(State& state,Loader load) {
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto xv=tensor_test::make({}, {1});const std::array input{InputBinding{x,xv.view()}};
    const std::array nodes{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    auto idle=take(inspect_named_training(state));REQUIRE(idle.completed_steps==0 && idle.pending_mean_gradients.empty());
    REQUIRE(accumulate_named_graph(state,graph,nodes,input,loss,3));
    auto pending=take(inspect_named_training(state));auto image=take(checkpoint_named_training(state));
    REQUIRE(pending.completed_steps==0 && pending.microbatches==1 && pending.total_weight==3 && pending.next_learning_rate==.1f);
    REQUIRE(pending.parameters[0].name=="bias" && pending.pending_mean_gradients[0].name=="bias" && scalar(pending.pending_mean_gradients[0].tensor.view())==6);
    REQUIRE(write_f32(pending.parameters[0].tensor.view(),{},999));REQUIRE(write_f32(pending.pending_mean_gradients[0].tensor.view(),{},999));
    auto current=take(inspect_named_training(state));REQUIRE(scalar(current.parameters[0].tensor.view())==1 && scalar(current.pending_mean_gradients[0].tensor.view())==6);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==3);
    auto fault=apply_named_accumulated_gradients(state,-1.0);REQUIRE(!fault);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.total_weight()==3);
    auto resumed=take(load(image.bytes()));
    REQUIRE(resumed.optimizer.step_count()==0 && resumed.accumulator.microbatches()==1 && resumed.accumulator.total_weight()==3);
    auto receipt=take(apply_named_accumulated_gradients(state)),other=take(apply_named_accumulated_gradients(resumed));
    REQUIRE(receipt.completed_steps==1 && other.completed_steps==1 && receipt.total_weight==3);
    REQUIRE(state.accumulator.microbatches()==0 && resumed.accumulator.microbatches()==0);
    for(std::size_t i=0;i<state.parameters.size();++i)REQUIRE(scalar(state.parameters[i].tensor.view())==scalar(resumed.parameters[i].tensor.view()));
    REQUIRE(scalar(current.parameters[0].tensor.view())==1 && scalar(current.pending_mean_gradients[0].tensor.view())==6);
    auto after=take(inspect_named_training(state));REQUIRE(after.completed_steps==1 && after.pending_mean_gradients.empty());
    auto idle_image=take(checkpoint_named_training(state));auto restored_idle=take(load(idle_image.bytes()));
    REQUIRE(restored_idle.optimizer.step_count()==1 && restored_idle.accumulator.microbatches()==0);
}
int main(){
    const auto schedule=OptimizerSchedule::constant(.1f);
    const std::array ac{tc::AdamWGroupEntryConfig{"bias",.1f},tc::AdamWGroupEntryConfig{"weight",.1f}};
    const std::array mc{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    const std::array rc{tc::RMSPropGroupEntryConfig{"bias",.1f},tc::RMSPropGroupEntryConfig{"weight",.1f}};
    auto a=take(create_named_adamw_training(parameters(),ac,schedule));auto m=take(create_named_momentum_training(parameters(),mc,schedule));auto r=take(create_named_rmsprop_training(parameters(),rc,schedule));
    run(a,[&](cx::Bytes image){return tc::load_accumulated_adamw_group(image,ac,schedule);});
    run(m,[&](cx::Bytes image){return tc::load_accumulated_momentum_group(image,mc,schedule);});
    run(r,[&](cx::Bytes image){return tc::load_accumulated_rmsprop_group(image,rc,schedule);});
    m.parameters[1].name=m.parameters[0].name;REQUIRE(!checkpoint_named_training(m));
}
