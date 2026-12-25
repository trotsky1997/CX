// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/tensor/training_step.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
int main(){
    auto a=tensor_test::make({1},{1e10f}),b=tensor_test::make({}, {2}),small=tensor_test::make({1},{1}),negative=tensor_test::make({1},{-1e10f});
    WeightedGradientAccumulator acc;
    REQUIRE(acc.accumulate(std::array<TensorView,2>{a.view(),b.view()},2));
    REQUIRE(acc.accumulate(std::array<TensorView,2>{small.view(),b.view()},1));
    const std::array<std::string_view,2> names{"weight","bias"},reversed{"bias","weight"};
    auto image=take(tc::save_weighted_accumulator(acc,names));
    auto raw=take(checkpoint::load(image.bytes()));REQUIRE(raw.step=="weighted-gradient/1:2:3");
    REQUIRE(raw.tensors.size()==2 && raw.tensors[0].tensor.dtype()==DType::f64 && raw.tensors[1].tensor.dtype()==DType::f64);
    auto restored=take(tc::load_weighted_accumulator(image.bytes(),reversed));
    REQUIRE(restored.microbatches()==2 && restored.total_weight()==3);
    REQUIRE(acc.accumulate(std::array<TensorView,2>{negative.view(),b.view()},2));
    REQUIRE(restored.accumulate(std::array<TensorView,2>{b.view(),negative.view()},2));
    auto before=take(acc.mean()),after=take(restored.mean());
    REQUIRE(at(before[0].view(),0)==.2f && at(after[1].view(),0)==.2f && at(after[0].view(),0)==2);
    // The restored exact F64 sum participates in a real update; a rounded
    // saved F32 mean would lose the small residual on cancellation.
    std::vector<MomentumSGD> states;
    auto bias=tensor_test::make({}, {1}),weight=tensor_test::make({1},{2});
    states.push_back(take(MomentumSGD::create(bias.view(),.1f,0)));states.push_back(take(MomentumSGD::create(weight.view(),.1f,0)));
    auto group=take(ScheduledMomentumSGDGroup::from_optimizers(std::move(states),OptimizerSchedule::constant(.1f)));
    std::stop_source stop;stop.request_stop();
    auto cancelled=apply_accumulated_gradients(group,restored,std::array<TensorView,2>{bias.view(),weight.view()},std::nullopt,stop.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(group.step_count()==0 && restored.microbatches()==3 && restored.total_weight()==5);
    REQUIRE(at(take(restored.mean())[1].view(),0)==.2f);
    auto applied=take(apply_accumulated_gradients(group,restored,std::array<TensorView,2>{bias.view(),weight.view()}));
    REQUIRE(applied.microbatches==3 && applied.total_weight==5 && at(applied.parameters[0].view(),0)==.8f && at(applied.parameters[1].view(),0)==1.98f);
    REQUIRE(restored.microbatches()==0 && restored.total_weight()==0 && group.step_count()==1 && applied.completed_steps==1);
    REQUIRE(!tc::save_weighted_accumulator(restored,names));
    const std::array<std::string_view,2> duplicate{"weight","weight"};REQUIRE(!tc::load_weighted_accumulator(image.bytes(),duplicate));
    REQUIRE(!tc::save_weighted_accumulator(acc,duplicate));
    auto f32=take(checkpoint::save("weighted-gradient/1:2:3",std::vector<checkpoint::NamedTensorView>{{"weight",a.view()},{"bias",b.view()}}));
    REQUIRE(!tc::load_weighted_accumulator(f32.bytes(),names));
    const std::vector<checkpoint::NamedTensorView> sums{{raw.tensors[0].name,raw.tensors[0].tensor.view()},{raw.tensors[1].name,raw.tensors[1].tensor.view()}};
    auto bad=take(checkpoint::save("weighted-gradient/1:4:3",sums));REQUIRE(!tc::load_weighted_accumulator(bad.bytes(),names));
    auto not_acc=take(checkpoint::save("2",sums));REQUIRE(!tc::load_weighted_accumulator(not_acc.bytes(),names));
    checkpoint::LoadLimits limits;limits.max_entries=1;REQUIRE(!tc::load_weighted_accumulator(image.bytes(),names,limits));
}
