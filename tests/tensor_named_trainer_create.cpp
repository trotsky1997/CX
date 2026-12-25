// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
std::vector<checkpoint::NamedTensor> parameters(){std::vector<checkpoint::NamedTensor> p;p.emplace_back("weight",tensor_test::make({}, {2}));p.emplace_back("bias",tensor_test::make({}, {1}));return p;}
template<class State>
void run(State& state) {
    REQUIRE(state.parameters[0].name=="bias" && state.parameters[1].name=="weight");
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==0);
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto x1=tensor_test::make({}, {1});const std::array input{InputBinding{x,x1.view()}};
    const std::array assignment{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    REQUIRE(accumulate_named_graph(state,graph,assignment,input,loss,3));
    auto mean=take(state.accumulator.mean());REQUIRE(scalar(mean[0].view())==6 && scalar(mean[1].view())==6);
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==3);
    auto failed=apply_named_accumulated_gradients(state,-1.0);
    REQUIRE(!failed && state.optimizer.step_count()==0 && state.accumulator.total_weight()==3);
    REQUIRE(scalar(state.parameters[0].tensor.view())==1 && scalar(state.parameters[1].tensor.view())==2);
    auto receipt=take(apply_named_accumulated_gradients(state));
    REQUIRE(receipt.completed_steps==1 && receipt.microbatches==1 && receipt.total_weight==3);
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && state.accumulator.total_weight()==0);
    REQUIRE(scalar(state.parameters[0].tensor.view())<1 && scalar(state.parameters[1].tensor.view())<2);
}
int main(){
    const auto schedule=OptimizerSchedule::constant(.1f);
    const std::array ac{tc::AdamWGroupEntryConfig{"bias",.1f},tc::AdamWGroupEntryConfig{"weight",.1f}};
    const std::array mc{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    const std::array rc{tc::RMSPropGroupEntryConfig{"bias",.1f},tc::RMSPropGroupEntryConfig{"weight",.1f}};
    auto adam=take(create_named_adamw_training(parameters(),ac,schedule));auto mom=take(create_named_momentum_training(parameters(),mc,schedule));auto rms=take(create_named_rmsprop_training(parameters(),rc,schedule));
    run(adam);run(mom);run(rms);
    REQUIRE(scalar(adam.optimizer.optimizers()[0].first_moment())>0);
    REQUIRE(scalar(mom.optimizer.optimizers()[0].velocity())==6);
    REQUIRE(scalar(rms.optimizer.optimizers()[0].mean_square())>0);
    auto dup=ac;dup[1].name="bias";REQUIRE(!create_named_adamw_training(parameters(),dup,schedule));
    auto missing=mc;missing[0].name="unknown";REQUIRE(!create_named_momentum_training(parameters(),missing,schedule));
    auto invalid=rc;invalid[1].epsilon=-1;REQUIRE(!create_named_rmsprop_training(parameters(),invalid,schedule));
    auto wrong=parameters();wrong[1].name=wrong[0].name;REQUIRE(!create_named_adamw_training(std::move(wrong),ac,schedule));
}
