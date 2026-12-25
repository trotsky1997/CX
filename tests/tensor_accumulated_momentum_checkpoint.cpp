// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/tensor/training_step.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
void equal(TensorView a,TensorView b){REQUIRE(a.shape()==b.shape());for(std::size_t i=0;i<take(elements(a.shape()));++i){const auto ix=index_from_linear(a.shape(),i);REQUIRE(take(read_f32(a,ix))==take(read_f32(b,ix)));}}
int main(){
    auto w=tensor_test::make({2},{.5,-.3}),bias=tensor_test::make({}, {.1}),g=tensor_test::make({2},{1,-2}),gb=tensor_test::make({}, {3});
    const std::array cfg{tc::MomentumGroupEntryConfig{"weight",.8f,.7f,.1f},tc::MomentumGroupEntryConfig{"bias",.7f,.3f,0}};
    std::vector<MomentumSGD> states;
    states.push_back(take(MomentumSGD::create(w.view(),.8f,.7f,.1f)));states.push_back(take(MomentumSGD::create(bias.view(),.7f,.3f,0)));
    const auto schedule=OptimizerSchedule::step(.1f,1,.5f);
    auto group=take(ScheduledMomentumSGDGroup::from_optimizers(std::move(states),schedule));
    const std::array<TensorView,2> params{w.view(),bias.view()},grads{g.view(),gb.view()};
    auto first=take(group.step(params,grads));
    WeightedGradientAccumulator accumulator;REQUIRE(accumulator.accumulate(grads,3));
    const std::array<checkpoint::NamedTensorView,2> named{{{"weight",first[0].view()},{"bias",first[1].view()}}};
    auto image=take(tc::save_accumulated_momentum_group(group,named,accumulator));
    auto raw=take(tc::load(image.bytes()));REQUIRE(raw.step=="momentum-accumulated/1:1:1:3" && raw.gradients.size()==2 && raw.gradients[0].tensor.dtype()==DType::f64 && raw.first_moments.size()==2 && raw.second_moments.empty());
    const std::array reverse{cfg[1],cfg[0]};auto restored=take(tc::load_accumulated_momentum_group(image.bytes(),reverse,schedule));
    REQUIRE(restored.optimizer.step_count()==1 && restored.accumulator.microbatches()==1 && restored.accumulator.total_weight()==3);
    REQUIRE(restored.optimizer.next_learning_rate()==group.next_learning_rate());equal(restored.optimizer.optimizers()[0].velocity(),group.optimizers()[1].velocity());
    auto g2=tensor_test::make({2},{-2,3}),gb2=tensor_test::make({}, {-1});
    REQUIRE(accumulator.accumulate(std::array<TensorView,2>{g2.view(),gb2.view()},1));
    REQUIRE(restored.accumulator.accumulate(std::array<TensorView,2>{gb2.view(),g2.view()},1));
    const std::array<TensorView,2> p1{first[0].view(),first[1].view()},rp{restored.parameters[0].tensor.view(),restored.parameters[1].tensor.view()};
    std::stop_source cancel;cancel.request_stop();
    auto stopped=apply_accumulated_gradients(restored.optimizer,restored.accumulator,rp,1.0,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(restored.optimizer.step_count()==1 && restored.accumulator.microbatches()==2 && restored.accumulator.total_weight()==4);
    equal(restored.optimizer.optimizers()[0].velocity(),group.optimizers()[1].velocity());
    auto faulty=apply_accumulated_gradients(restored.optimizer,restored.accumulator,std::array<TensorView,2>{rp[1],rp[0]},1.0);
    REQUIRE(!faulty && restored.optimizer.step_count()==1 && restored.accumulator.total_weight()==4);
    equal(restored.optimizer.optimizers()[0].velocity(),group.optimizers()[1].velocity());
    auto continuous=take(apply_accumulated_gradients(group,accumulator,p1,1.0));
    auto resumed=take(apply_accumulated_gradients(restored.optimizer,restored.accumulator,rp,1.0));
    REQUIRE(resumed.completed_steps==2 && resumed.microbatches==2 && resumed.total_weight==4 && resumed.pre_clip_norm==continuous.pre_clip_norm && resumed.clip_scale==continuous.clip_scale);
    REQUIRE(restored.optimizer.step_count()==2 && restored.accumulator.microbatches()==0 && restored.accumulator.total_weight()==0);
    equal(resumed.parameters[0].view(),continuous.parameters[1].view());equal(resumed.parameters[1].view(),continuous.parameters[0].view());
    equal(restored.optimizer.optimizers()[1].velocity(),group.optimizers()[0].velocity());
    const std::array<checkpoint::NamedTensorView,2> new_named{{{"weight",continuous.parameters[0].view()},{"bias",continuous.parameters[1].view()}}};
    auto idle=take(tc::save_accumulated_momentum_group(group,new_named,accumulator));auto empty=take(tc::load_accumulated_momentum_group(idle.bytes(),cfg,schedule));REQUIRE(empty.optimizer.step_count()==2 && !empty.accumulator.microbatches());
    REQUIRE(!tc::load_momentum_group(image.bytes(),cfg,schedule));auto ordinary=take(tc::save_momentum_group(group,new_named));REQUIRE(!tc::load_accumulated_momentum_group(ordinary.bytes(),cfg,schedule));
    WeightedGradientAccumulator wrong;REQUIRE(wrong.accumulate(std::array<TensorView,2>{gb.view(),g.view()},1));REQUIRE(!tc::save_accumulated_momentum_group(group,new_named,wrong));
    auto invalid=cfg;invalid[0].name="unknown";REQUIRE(!tc::load_accumulated_momentum_group(image.bytes(),invalid,schedule));
    checkpoint::LoadLimits limit;limit.max_entries=1;REQUIRE(!tc::load_accumulated_momentum_group(image.bytes(),cfg,schedule,limit));
}
