// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
#include <limits>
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
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b}));
    auto loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto x1=tensor_test::make({}, {1}),x2=tensor_test::make({}, {2});
    const std::array mapping{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    REQUIRE(accumulate_named_graph(state,graph,mapping,std::array{InputBinding{x,x1.view()}},loss,1));
    const std::array independent_bindings{InputBinding{w,state.parameters[1].tensor.view()},InputBinding{b,state.parameters[0].tensor.view()},InputBinding{x,x2.view()}};
    auto external=take(differentiate(graph,independent_bindings,loss,std::array{w,b}));
    REQUIRE(scalar(external[0].view())==20 && scalar(external[1].view())==10);
    const std::array<checkpoint::NamedTensorView,2> grads{{{"weight",external[0].view()},{"bias",external[1].view()}}};
    REQUIRE(!accumulate_named_gradients(state,grads,3,1));
    auto dup=grads;dup[1].name="weight";REQUIRE(!accumulate_named_gradients(state,dup,3,0));
    auto malformed=grads;auto vector=tensor_test::make({1},{3});malformed[1].tensor=vector.view();REQUIRE(!accumulate_named_gradients(state,malformed,3,0));
    auto invalid=tensor_test::make({}, {std::numeric_limits<float>::infinity()});malformed=grads;malformed[1].tensor=invalid.view();REQUIRE(!accumulate_named_gradients(state,malformed,3,0));
    REQUIRE(!accumulate_named_gradients(state,grads,0,0));
    std::stop_source cancel;cancel.request_stop();auto cancelled=accumulate_named_gradients(state,grads,3,0,cancel.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    auto prior=take(state.accumulator.mean());REQUIRE(scalar(prior[0].view())==6 && scalar(prior[1].view())==6);
    REQUIRE(accumulate_named_gradients(state,grads,3,0));
    REQUIRE(state.accumulator.microbatches()==2 && state.accumulator.total_weight()==4);
    auto mean=take(state.accumulator.mean());REQUIRE(scalar(mean[0].view())==9 && scalar(mean[1].view())==16.5f);
    REQUIRE(write_f32(external[0].view(),{},123));
    mean=take(state.accumulator.mean());REQUIRE(scalar(mean[1].view())==16.5f);
    auto report=take(apply_named_accumulated_gradients(state));
    REQUIRE(report.completed_steps==1 && report.microbatches==2 && report.total_weight==4);
    REQUIRE(std::abs(scalar(state.parameters[0].tensor.view())-.1f)<1e-6f && std::abs(scalar(state.parameters[1].tensor.view())-.35f)<1e-6f);
    REQUIRE(scalar(state.optimizer.optimizers()[0].velocity())==9 && scalar(state.optimizer.optimizers()[1].velocity())==16.5f);
    REQUIRE(!accumulate_named_gradients(state,grads,3,0));
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0 && state.accumulator.total_weight()==0);
}
