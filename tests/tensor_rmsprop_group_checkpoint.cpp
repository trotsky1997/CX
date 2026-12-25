// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/tensor/training_step.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
void equal(TensorView a,TensorView b){REQUIRE(a.shape()==b.shape());for(std::size_t i=0;i<take(elements(a.shape()));++i){const auto idx=index_from_linear(a.shape(),i);REQUIRE(take(read_f32(a,idx))==take(read_f32(b,idx)));}}
int main(){
    auto w=tensor_test::make({2},{.5,-.3}),bias=tensor_test::make({}, {.1});
    auto g=tensor_test::make({2},{1,-2}),gb=tensor_test::make({}, {3});
    const std::array cfg{tc::RMSPropGroupEntryConfig{"layer.weight",.8f,.7f,.01f,.1f},tc::RMSPropGroupEntryConfig{"layer/bias",.7f,.3f,.02f,0}};
    std::vector<RMSProp> states;
    states.push_back(take(RMSProp::create(w.view(),.8f,.7f,.01f,.1f)));states.push_back(take(RMSProp::create(bias.view(),.7f,.3f,.02f,0)));
    auto schedule=OptimizerSchedule::step(.1f,1,.5f);
    auto group=take(ScheduledRMSPropGroup::from_optimizers(std::move(states),schedule));
    const std::array<TensorView,2> params{w.view(),bias.view()},grads{g.view(),gb.view()};
    auto first=take(group.step(params,grads));
    const std::array<checkpoint::NamedTensorView,2> named_params{{{"layer.weight",first[0].view()},{"layer/bias",first[1].view()}}}, named_grads{{{"layer/bias",grads[1]},{"layer.weight",grads[0]}}};
    auto image=take(tc::save_rmsprop_group(group,named_params,named_grads));
    auto generic=take(tc::load(image.bytes()));
    REQUIRE(generic.step=="1" && generic.second_moments.size()==2 && generic.first_moments.empty());
    const std::array reversed{cfg[1],cfg[0]};
    auto restored=take(tc::load_rmsprop_group(image.bytes(),reversed,schedule));
    REQUIRE(restored.optimizer.step_count()==1 && restored.optimizer.next_learning_rate()==group.next_learning_rate());
    REQUIRE(restored.parameters[0].name=="layer/bias" && restored.gradients[1].name=="layer.weight");
    equal(restored.optimizer.optimizers()[0].mean_square(),group.optimizers()[1].mean_square());equal(restored.gradients[1].tensor.view(),grads[0]);
    const std::array<TensorView,2> p1{first[0].view(),first[1].view()},rp{restored.parameters[0].tensor.view(),restored.parameters[1].tensor.view()},rg{restored.gradients[0].tensor.view(),restored.gradients[1].tensor.view()};
    auto next=take(group.step(p1,grads));auto resumed=take(restored.optimizer.step(rp,rg));
    equal(next[0].view(),resumed[1].view());equal(next[1].view(),resumed[0].view());REQUIRE(restored.optimizer.step_count()==2);
    auto no_grad=take(tc::save_rmsprop_group(group,named_params));REQUIRE(take(tc::load_rmsprop_group(no_grad.bytes(),cfg,schedule)).gradients.empty());
    auto badcfg=cfg;badcfg[1].name="missing";REQUIRE(!tc::load_rmsprop_group(image.bytes(),badcfg,schedule));
    badcfg=cfg;badcfg[1].name=badcfg[0].name;REQUIRE(!tc::load_rmsprop_group(image.bytes(),badcfg,schedule));
    auto badparams=named_params;badparams[1].name=badparams[0].name;REQUIRE(!tc::save_rmsprop_group(group,badparams));
    auto badgrads=named_grads;badgrads[0].tensor=g.view();REQUIRE(!tc::save_rmsprop_group(group,named_params,badgrads));
    const std::array<checkpoint::NamedTensorView,2> mean_squares{{{"layer.weight",group.optimizers()[0].mean_square()},{"layer/bias",group.optimizers()[1].mean_square()}}};
    auto wrong_map=take(tc::save({"2",named_params,{},mean_squares,mean_squares}));REQUIRE(!tc::load_rmsprop_group(wrong_map.bytes(),cfg,schedule));
    auto invalid_step=take(tc::save({"-1",named_params,{},{},mean_squares}));REQUIRE(!tc::load_rmsprop_group(invalid_step.bytes(),cfg,schedule));
    auto negative=tensor_test::make({}, {-1});auto invalid=mean_squares;invalid[1].tensor=negative.view();
    auto negative_state=take(tc::save({"2",named_params,{},{},invalid}));REQUIRE(!tc::load_rmsprop_group(negative_state.bytes(),cfg,schedule));
    checkpoint::LoadLimits limit;limit.max_entries=1;REQUIRE(!tc::load_rmsprop_group(image.bytes(),cfg,schedule,limit));
}
