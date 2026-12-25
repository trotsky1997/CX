// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/scheduled_adamw.hpp>
#include <cx/tensor/autograd.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
using namespace cx::tensor;
template<class T> T take(Result<T> r){REQUIRE(r);return std::move(*r);}
float at(TensorView v,std::size_t i){return take(read_f32(v,index_from_linear(v.shape(),i)));}
void equal(TensorView a,TensorView b){REQUIRE(a.shape()==b.shape());for(std::size_t i=0;i<take(elements(a.shape()));++i)REQUIRE(at(a,i)==at(b,i));}
int main() {
    Graph graph;auto x=take(graph.input(DType::f32,{2})),w=take(graph.input(DType::f32,{2})),bias=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{x,w}));
    auto sum=take(graph.operation(GraphOp::sum,std::array{prod}));
    auto loss=take(graph.operation(GraphOp::add,std::array{sum,bias}));
    auto xv=tensor_test::make({2},{1,-2}),wv=tensor_test::make({2},{.5,-.5}),bv=tensor_test::make({}, {.3});
    auto wopt=take(AdamW::create(wv.view(),.8f,.7f,.9f,.01f,.1f));
    auto bopt=take(AdamW::create(bv.view(),.7f,.3f,.8f,.02f,0));
    auto schedule=OptimizerSchedule::step(.1f,1,.5f);
    ScheduledAdamW refw(take(wopt.clone()),schedule),refb(take(bopt.clone()),schedule);
    std::vector<AdamW> states;states.push_back(std::move(wopt));states.push_back(std::move(bopt));
    auto group=take(ScheduledAdamWGroup::from_optimizers(std::move(states),schedule));
    REQUIRE(group.step_count()==0 && std::abs(group.next_learning_rate()-.1f)<1e-6);
    const std::array bind{InputBinding{x,xv.view()},InputBinding{w,wv.view()},InputBinding{bias,bv.view()}};
    auto grad=take(differentiate(graph,bind,loss,std::array{w,bias}));
    const std::array<TensorView,2> params{wv.view(),bv.view()},grads{grad[0].view(),grad[1].view()};
    auto first=take(group.step(params,grads));auto rw=take(refw.step(params[0],grads[0])),rb=take(refb.step(params[1],grads[1]));
    equal(first[0].view(),rw.view());equal(first[1].view(),rb.view());
    REQUIRE(group.step_count()==1 && group.schedule_state().completed_steps==1 && std::abs(group.next_learning_rate()-.05f)<1e-6);
    auto snapshot=take(group.optimizers()[0].clone());
    auto invalid=tensor_test::make({}, {std::numeric_limits<float>::infinity()});
    const std::array<TensorView,2> firstparams{first[0].view(),first[1].view()},bad{grads[0],invalid.view()},shape_bad{grads[0],grads[0]};
    REQUIRE(!group.step(firstparams,bad));REQUIRE(!group.step(firstparams,shape_bad));REQUIRE(!group.step(firstparams,std::array<TensorView,1>{grads[0]}));
    std::stop_source cancel;cancel.request_stop();auto stopped=group.step(firstparams,grads,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled && group.step_count()==1);
    equal(group.optimizers()[0].first_moment(),snapshot.first_moment());equal(group.optimizers()[0].second_moment(),snapshot.second_moment());
    equal(group.optimizers()[1].first_moment(),refb.optimizer().first_moment());equal(group.optimizers()[1].second_moment(),refb.optimizer().second_moment());
    const auto resume_state=group.schedule_state();
    std::vector<AdamW> saved;for(const auto& state:group.optimizers())saved.push_back(take(state.clone()));
    auto resumed=take(ScheduledAdamWGroup::from_optimizers(std::move(saved),OptimizerSchedule::from_state(resume_state)));
    auto second=take(group.step(firstparams,grads));auto resumed_second=take(resumed.step(firstparams,grads));
    rw=take(refw.step(firstparams[0],grads[0]));rb=take(refb.step(firstparams[1],grads[1]));
    equal(second[0].view(),rw.view());equal(second[1].view(),rb.view());
    equal(second[0].view(),resumed_second[0].view());equal(second[1].view(),resumed_second[1].view());
    REQUIRE(group.step_count()==2 && resumed.step_count()==2 && std::abs(group.next_learning_rate()-.025f)<1e-6);
    REQUIRE(snapshot.step_count()==1); // independent owned copy.
    REQUIRE(!ScheduledAdamWGroup::from_optimizers({},schedule));
    std::vector<AdamW> mismatched;mismatched.push_back(std::move(snapshot));mismatched.push_back(take(group.optimizers()[1].clone()));
    REQUIRE(!ScheduledAdamWGroup::from_optimizers(std::move(mismatched),schedule));
}
