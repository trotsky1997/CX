// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
std::vector<checkpoint::NamedTensor> parameters(float weight=2){std::vector<checkpoint::NamedTensor> p;p.emplace_back("weight",tensor_test::make({}, {weight}));p.emplace_back("bias",tensor_test::make({}, {1}));return p;}
int main(){
    const auto schedule=OptimizerSchedule::constant(.1f);
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}},reverse{cfg[1],cfg[0]};
    auto target=take(create_named_momentum_training(parameters(),cfg,schedule)),source=take(create_named_momentum_training(parameters(),reverse,schedule));
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto x1=tensor_test::make({}, {1}),x2=tensor_test::make({}, {2});
    const std::array nodes{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    REQUIRE(accumulate_named_graph(target,graph,nodes,std::array{InputBinding{x,x1.view()}},loss,1));
    REQUIRE(accumulate_named_graph(source,graph,nodes,std::array{InputBinding{x,x2.view()}},loss,3));
    REQUIRE(accumulate_named_graph(source,graph,nodes,std::array{InputBinding{x,x2.view()}},loss,1));
    auto changed=take(create_named_momentum_training(parameters(3),reverse,schedule));
    REQUIRE(accumulate_named_graph(changed,graph,nodes,std::array{InputBinding{x,x2.view()}},loss,1));
    REQUIRE(!merge_named_pending_gradients(target,changed));REQUIRE(!merge_named_pending_gradients(target,target));
    std::stop_source cancel;cancel.request_stop();auto cancelled=merge_named_pending_gradients(target,source,cancel.get_token());REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(target.accumulator.microbatches()==1 && target.accumulator.total_weight()==1 && target.optimizer.step_count()==0);
    auto before=take(target.accumulator.mean());REQUIRE(scalar(before[0].view())==6 && scalar(before[1].view())==6);
    REQUIRE(merge_named_pending_gradients(target,source));
    REQUIRE(target.accumulator.microbatches()==3 && target.accumulator.total_weight()==5 && source.accumulator.microbatches()==2 && source.accumulator.total_weight()==4);
    auto means=take(target.accumulator.mean());REQUIRE(scalar(means[0].view())==9.2f && scalar(means[1].view())==17.2f);
    auto receipt=take(apply_named_accumulated_gradients(target));REQUIRE(receipt.completed_steps==1 && receipt.microbatches==3 && receipt.total_weight==5);
    REQUIRE(target.accumulator.microbatches()==0 && target.optimizer.step_count()==1);
    REQUIRE(scalar(target.optimizer.optimizers()[0].velocity())==9.2f && scalar(target.optimizer.optimizers()[1].velocity())==17.2f);
    REQUIRE(!merge_named_pending_gradients(target,source));
    // Exact F64 sum preservation: cancellation leaves residual even though
    // converting either local partial sum to an F32 mean would lose it.
    WeightedGradientAccumulator a,c;
    auto big=tensor_test::make({}, {1e10f}),small=tensor_test::make({}, {1}),negative=tensor_test::make({}, {-1e10f});
    REQUIRE(a.accumulate(std::array<TensorView,1>{big.view()},2));REQUIRE(a.accumulate(std::array<TensorView,1>{small.view()},1));
    REQUIRE(c.accumulate(std::array<TensorView,1>{negative.view()},2));
    REQUIRE(a.merge(c));REQUIRE(a.microbatches()==3 && a.total_weight()==5 && scalar(take(a.mean())[0].view())==.2f);
    WeightedGradientAccumulator over;REQUIRE(over.accumulate(std::array<TensorView,1>{small.view()},std::numeric_limits<std::size_t>::max()));
    REQUIRE(!over.merge(c));REQUIRE(over.microbatches()==1 && over.total_weight()==std::numeric_limits<std::size_t>::max());
}
