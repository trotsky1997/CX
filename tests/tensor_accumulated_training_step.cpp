// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/training_step.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main() {
    Graph g;auto x=take(g.input(DType::f32,{2})),w=take(g.input(DType::f32,{2})),b=take(g.input(DType::f32,{}));
    auto p=take(g.operation(GraphOp::mul,std::array{x,w})),s=take(g.operation(GraphOp::sum,std::array{p})),loss=take(g.operation(GraphOp::add,std::array{s,b}));
    auto xv=tensor_test::make({2},{4,0}),x2=tensor_test::make({2},{0,4}),wv=tensor_test::make({2},{1,2}),bv=tensor_test::make({}, {3});
    const std::array b1{InputBinding{x,xv.view()},InputBinding{w,wv.view()},InputBinding{b,bv.view()}},
        b2{InputBinding{x,x2.view()},InputBinding{w,wv.view()},InputBinding{b,bv.view()}};
    const std::array targets{w,b};
    WeightedGradientAccumulator acc;REQUIRE(acc.accumulate_graph(g,b1,loss,targets,1));REQUIRE(acc.accumulate_graph(g,b2,loss,targets,3));
    // Actual mean gradients [1,3], scalar 1. Clip globally to sqrt(11)/2 => [.5,1.5,.5].
    std::vector<MomentumSGD> states;
    states.push_back(take(MomentumSGD::create(wv.view(),.8f,0)));states.push_back(take(MomentumSGD::create(bv.view(),.3f,0)));
    auto schedule=OptimizerSchedule::step(.5f,1,.5f);
    auto group=take(ScheduledMomentumSGDGroup::from_optimizers(std::move(states),schedule));
    const std::array<TensorView,2> params{wv.view(),bv.view()},bad{wv.view(),wv.view()};
    REQUIRE(!apply_accumulated_gradients(group,acc,bad,1.));
    REQUIRE(!apply_accumulated_gradients(group,acc,params,-1.));
    std::stop_source cancel;cancel.request_stop();auto stopped=apply_accumulated_gradients(group,acc,params,{},cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(group.step_count()==0 && acc.microbatches()==2 && acc.total_weight()==4);
    REQUIRE(at(group.optimizers()[0].velocity(),0)==0 && at(group.optimizers()[1].velocity(),0)==0);
    auto step=take(apply_accumulated_gradients(group,acc,params,std::sqrt(11.)/2));
    REQUIRE(step.microbatches==2 && step.total_weight==4 && step.completed_steps==1 && step.learning_rate==.5f);
    REQUIRE(step.pre_clip_norm && std::abs(*step.pre_clip_norm-std::sqrt(11.))<1e-12 && std::abs(step.clip_scale-.5)<1e-12);
    REQUIRE(at(step.parameters[0].view(),0)==.75f && at(step.parameters[0].view(),1)==1.25f && at(step.parameters[1].view(),0)==2.75f);
    REQUIRE(acc.microbatches()==0 && acc.total_weight()==0 && group.next_learning_rate()==.25f);
    REQUIRE(!apply_accumulated_gradients(group,acc,params));
    // No clipping: second update uses next scheduled rate and only new batch.
    REQUIRE(acc.accumulate_graph(g,b1,loss,targets,1));
    const std::array<TensorView,2> next{step.parameters[0].view(),step.parameters[1].view()};
    auto second=take(apply_accumulated_gradients(group,acc,next));
    REQUIRE(second.completed_steps==2 && second.microbatches==1 && second.total_weight==1 && second.learning_rate==.25f && !second.pre_clip_norm && second.clip_scale==1);
    REQUIRE(at(second.parameters[0].view(),0)==-.25f && at(second.parameters[0].view(),1)==1.25f && at(second.parameters[1].view(),0)==2.5f);
    // Other group types use the same successful-update consumption contract.
    GradientAccumulator unweighted;
    REQUIRE(unweighted.accumulate_graph(g,b1,loss,targets));REQUIRE(unweighted.accumulate_graph(g,b2,loss,targets));
    std::vector<AdamW> adam;adam.push_back(take(AdamW::create(wv.view(),.5f,0,0)));adam.push_back(take(AdamW::create(bv.view(),.5f,0,0)));
    auto ag=take(ScheduledAdamWGroup::from_optimizers(std::move(adam),schedule));
    auto as=take(apply_accumulated_gradients(ag,unweighted,params));
    REQUIRE(as.total_weight==2 && as.microbatches==2 && as.completed_steps==1 && unweighted.microbatches()==0);
    REQUIRE(std::abs(at(as.parameters[0].view(),0)-.5)<1e-6 && std::abs(at(as.parameters[0].view(),1)-1.5)<1e-6 && std::abs(at(as.parameters[1].view(),0)-2.5)<1e-6);
    std::vector<RMSProp> rms;rms.push_back(take(RMSProp::create(wv.view(),.5f,0,1e-8f)));rms.push_back(take(RMSProp::create(bv.view(),.5f,0,1e-8f)));
    auto rg=take(ScheduledRMSPropGroup::from_optimizers(std::move(rms),schedule));
    REQUIRE(unweighted.accumulate_graph(g,b1,loss,targets));
    auto rs=take(apply_accumulated_gradients(rg,unweighted,params));
    REQUIRE(rs.completed_steps==1 && rs.total_weight==1 && unweighted.microbatches()==0);
    REQUIRE(std::abs(at(rs.parameters[0].view(),0)-.5)<1e-6 && at(rs.parameters[0].view(),1)==2 && std::abs(at(rs.parameters[1].view(),0)-2.5)<1e-6);
}
