// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
void equal(TensorView a,TensorView b){REQUIRE(a.shape()==b.shape());for(std::size_t i=0;i<take(elements(a.shape()));++i){const auto idx=index_from_linear(a.shape(),i);REQUIRE(take(read_f32(a,idx))==take(read_f32(b,idx)));}}
int main() {
    auto w=tensor_test::make({2},{.5,-.3}),bias=tensor_test::make({}, {.1}),x=tensor_test::make({2},{1,-2});
    Graph graph;auto wi=take(graph.input(DType::f32,{2})),bi=take(graph.input(DType::f32,{})),xi=take(graph.input(DType::f32,{2}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{wi,xi})),sum=take(graph.operation(GraphOp::sum,std::array{prod}));
    auto loss=take(graph.operation(GraphOp::add,std::array{sum,bi}));
    const std::array binds{InputBinding{wi,w.view()},InputBinding{bi,bias.view()},InputBinding{xi,x.view()}};
    auto gradients=take(differentiate(graph,binds,loss,std::array{wi,bi}));
    const std::array cfg{tc::AdamWGroupEntryConfig{"layer.weight",.8f,.7f,.9f,.01f,.1f},
                        tc::AdamWGroupEntryConfig{"layer/bias",.7f,.3f,.8f,.02f,0}};
    std::vector<AdamW> states;
    states.push_back(take(AdamW::create(w.view(),.8f,.7f,.9f,.01f,.1f)));
    states.push_back(take(AdamW::create(bias.view(),.7f,.3f,.8f,.02f,0)));
    auto schedule=OptimizerSchedule::step(.1f,1,.5f);
    auto group=take(ScheduledAdamWGroup::from_optimizers(std::move(states),schedule));
    const std::array<TensorView,2> params{w.view(),bias.view()},grads{gradients[0].view(),gradients[1].view()};
    auto first=take(group.step(params,grads));
    const std::array<checkpoint::NamedTensorView,2> named_params{{{"layer.weight",first[0].view()},{"layer/bias",first[1].view()}}},
        named_grads{{{"layer/bias",grads[1]},{"layer.weight",grads[0]}}};
    auto image=take(tc::save_adamw_group(group,named_params,named_grads));
    auto generic=take(tc::load(image.bytes()));REQUIRE(generic.step=="1" && generic.parameters.size()==2 && generic.gradients.size()==2 && generic.first_moments.size()==2 && generic.second_moments.size()==2);
    const std::array reversed{cfg[1],cfg[0]};
    auto restored=take(tc::load_adamw_group(image.bytes(),reversed,schedule));
    REQUIRE(restored.optimizer.step_count()==1 && restored.parameters[0].name=="layer/bias" && restored.gradients[1].name=="layer.weight");
    equal(restored.parameters[0].tensor.view(),first[1].view());equal(restored.gradients[1].tensor.view(),grads[0]);
    equal(restored.optimizer.optimizers()[0].first_moment(),group.optimizers()[1].first_moment());
    equal(restored.optimizer.optimizers()[1].second_moment(),group.optimizers()[0].second_moment());
    const std::array<TensorView,2> p1{first[0].view(),first[1].view()},rp{restored.parameters[0].tensor.view(),restored.parameters[1].tensor.view()},
        rg{restored.gradients[0].tensor.view(),restored.gradients[1].tensor.view()};
    auto next=take(group.step(p1,grads));auto resumed=take(restored.optimizer.step(rp,rg));
    equal(next[0].view(),resumed[1].view());equal(next[1].view(),resumed[0].view());
    REQUIRE(restored.optimizer.step_count()==2 && restored.optimizer.next_learning_rate()==group.next_learning_rate());
    auto no_grad=take(tc::save_adamw_group(group,named_params));auto nog=take(tc::load_adamw_group(no_grad.bytes(),cfg,schedule));REQUIRE(nog.gradients.empty());
    auto badcfg=cfg;badcfg[1].name="missing";REQUIRE(!tc::load_adamw_group(image.bytes(),badcfg,schedule));
    badcfg=cfg;badcfg[1].name=badcfg[0].name;REQUIRE(!tc::load_adamw_group(image.bytes(),badcfg,schedule));
    auto badparams=named_params;badparams[1].name=badparams[0].name;REQUIRE(!tc::save_adamw_group(group,badparams));
    auto badgrads=named_grads;badgrads[0].name="unknown";REQUIRE(!tc::save_adamw_group(group,named_params,badgrads));
    badgrads=named_grads;badgrads[0].tensor=grads[0];REQUIRE(!tc::save_adamw_group(group,named_params,badgrads));
    const std::array<checkpoint::NamedTensorView,2> moments{{{"layer.weight",group.optimizers()[0].first_moment()},{"layer/bias",group.optimizers()[1].first_moment()}}},
        seconds{{{"layer.weight",group.optimizers()[0].second_moment()},{"layer/bias",group.optimizers()[1].second_moment()}}};
    auto invalid_step=take(tc::save({"-1",named_params,{},moments,seconds}));REQUIRE(!tc::load_adamw_group(invalid_step.bytes(),cfg,schedule));
    auto missing=take(tc::save({"2",named_params,{},moments,std::span<const checkpoint::NamedTensorView>(seconds).first(1)}));
    REQUIRE(!tc::load_adamw_group(missing.bytes(),cfg,schedule));
    auto negative=tensor_test::make({}, {-1});auto invalid_seconds=seconds;invalid_seconds[1].tensor=negative.view();
    auto wrong_moment=take(tc::save({"2",named_params,{},moments,invalid_seconds}));REQUIRE(!tc::load_adamw_group(wrong_moment.bytes(),cfg,schedule));
    checkpoint::LoadLimits limit;limit.max_entries=1;REQUIRE(!tc::load_adamw_group(image.bytes(),cfg,schedule,limit));
}
