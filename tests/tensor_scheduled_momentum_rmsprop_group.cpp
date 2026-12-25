// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/scheduled_momentum_rmsprop.hpp>
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
#include <stop_token>
#include <type_traits>
using namespace cx::tensor;
template<class T>T take(Result<T> r){REQUIRE(r);return std::move(*r);}
void equal(TensorView a,TensorView b){REQUIRE(a.shape()==b.shape());for(std::size_t i=0;i<take(elements(a.shape()));++i){auto ix=index_from_linear(a.shape(),i);REQUIRE(take(read_f32(a,ix))==take(read_f32(b,ix)));}}
template<class O>TensorView moment(const O& o){if constexpr(std::is_same_v<O,MomentumSGD>)return o.velocity();else return o.mean_square();}
template<class O,class Group,class Scheduled>
void run(O w,O bias,const std::array<TensorView,2>& params,const std::array<TensorView,2>& gradients) {
    const auto schedule=OptimizerSchedule::step(.125f,1,.5f);
    Scheduled refw(take(w.clone()),schedule),refb(take(bias.clone()),schedule);
    std::vector<O> states;states.push_back(std::move(w));states.push_back(std::move(bias));
    auto group=take(Group::from_optimizers(std::move(states),schedule));
    REQUIRE(group.step_count()==0 && group.next_learning_rate()==.125f);
    auto first=take(group.step(params,gradients));
    auto rw=take(refw.step(params[0],gradients[0])),rb=take(refb.step(params[1],gradients[1]));
    equal(first[0].view(),rw.view());equal(first[1].view(),rb.view());
    REQUIRE(group.step_count()==1 && group.next_learning_rate()==.0625f);
    auto snapshot=take(group.optimizers()[0].clone());
    const std::array<TensorView,2> firstparams{first[0].view(),first[1].view()},badshape{gradients[0],gradients[0]};
    auto invalid=tensor_test::make({}, {std::numeric_limits<float>::infinity()});
    const std::array<TensorView,2> bad{gradients[0],invalid.view()};
    REQUIRE(!group.step(firstparams,bad));REQUIRE(!group.step(firstparams,badshape));
    REQUIRE(!group.step(firstparams,std::array<TensorView,1>{gradients[0]}));
    std::stop_source cancel;cancel.request_stop();auto stopped=group.step(firstparams,gradients,cancel.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    REQUIRE(group.step_count()==1 && group.next_learning_rate()==.0625f);
    equal(moment(group.optimizers()[0]),moment(snapshot));equal(moment(group.optimizers()[1]),moment(refb.optimizer()));
    auto saved_schedule=group.schedule_state();std::vector<O> saved;
    for(const auto& s:group.optimizers())saved.push_back(take(s.clone()));
    auto resumed=take(Group::from_optimizers(std::move(saved),OptimizerSchedule::from_state(saved_schedule)));
    auto second=take(group.step(firstparams,gradients)),replayed=take(resumed.step(firstparams,gradients));
    rw=take(refw.step(firstparams[0],gradients[0]));rb=take(refb.step(firstparams[1],gradients[1]));
    equal(second[0].view(),replayed[0].view());equal(second[1].view(),replayed[1].view());
    equal(second[0].view(),rw.view());equal(second[1].view(),rb.view());
    REQUIRE(group.step_count()==2 && group.next_learning_rate()==.03125f && resumed.step_count()==2 && snapshot.step_count()==1);
    REQUIRE(!Group::from_optimizers({},schedule));
    std::vector<O> mismatched;mismatched.push_back(std::move(snapshot));mismatched.push_back(take(group.optimizers()[1].clone()));
    REQUIRE(!Group::from_optimizers(std::move(mismatched),schedule));
}
int main() {
    Graph g;auto w=take(g.input(DType::f32,{2})),x=take(g.input(DType::f32,{2})),b=take(g.input(DType::f32,{}));
    auto p=take(g.operation(GraphOp::mul,std::array{w,x})),s=take(g.operation(GraphOp::sum,std::array{p})),loss=take(g.operation(GraphOp::add,std::array{s,b}));
    auto wv=tensor_test::make({2},{.5,-.2}),xv=tensor_test::make({2},{1,-2}),bv=tensor_test::make({}, {.3});
    auto gradients=take(differentiate(g,std::array{InputBinding{w,wv.view()},InputBinding{x,xv.view()},InputBinding{b,bv.view()}},loss,std::array{w,b}));
    const std::array<TensorView,2> params{wv.view(),bv.view()},grads{gradients[0].view(),gradients[1].view()};
    run<MomentumSGD,ScheduledMomentumSGDGroup,ScheduledMomentumSGD>(take(MomentumSGD::create(wv.view(),.5f,.7f,.1f)),take(MomentumSGD::create(bv.view(),.8f,.2f,0)),params,grads);
    run<RMSProp,ScheduledRMSPropGroup,ScheduledRMSProp>(take(RMSProp::create(wv.view(),.3f,.8f,.01f,.1f)),take(RMSProp::create(bv.view(),.7f,.5f,.02f,0)),params,grads);
}
