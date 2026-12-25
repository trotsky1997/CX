// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/scheduled_momentum_rmsprop.hpp>
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/tensor_gated_feed_forward.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView v){return take(read_f32(v,index_from_linear(v.shape(),0)));}
template<class Scheduled>
void verify(Scheduled& opt,TensorView p,TensorView g,TensorView bad) {
    std::stop_source stop;stop.request_stop();
    auto cancelled=opt.step(p,g,stop.get_token());REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(opt.step_count()==0 && opt.schedule_state().completed_steps==0 && opt.next_learning_rate()==.1f);
    auto wrong=opt.step(p,bad,std::stop_token{});REQUIRE(!wrong && opt.step_count()==0 && opt.next_learning_rate()==.1f);
}
int main(){
    auto input=tensor_test::make({1,1},{2}),gate=tensor_test::make({1,1},{.5}),up=tensor_test::make({1,1},{1}),down=tensor_test::make({1,1},{1});
    auto bad=tensor_test::make({1,1},{std::numeric_limits<float>::quiet_NaN()});
    for(auto op:{GatedFeedForwardOp::swiglu,GatedFeedForwardOp::geglu}) {
        GatedFeedForwardOptions options;options.operation=op;
        auto native=take(gated_feed_forward(input.view(),{gate.view(),up.view(),down.view()},options));
        const float expected=2*(op==GatedFeedForwardOp::swiglu ? 1/(1+std::exp(-1.f)) : .5f*(1+std::erf(1/std::sqrt(2.f))));
        REQUIRE(tensor_test::near(scalar(native.view()),expected));
        Graph graph;auto x=take(graph.input(DType::f32,{1,1})),g=take(graph.input(DType::f32,{1,1})),u=take(graph.input(DType::f32,{1,1})),d=take(graph.input(DType::f32,{1,1}));
        auto output=take(graph.gated_feed_forward(x,g,u,d,op)),loss=take(graph.operation(GraphOp::sum,std::array{output}));
        const std::array bindings{InputBinding{x,input.view()},InputBinding{g,gate.view()},InputBinding{u,up.view()},InputBinding{d,down.view()}};
        auto grad=take(differentiate(graph,bindings,loss,std::array{d}));REQUIRE(tensor_test::near(scalar(grad[0].view()),expected));
        auto schedule=OptimizerSchedule::step(.1f,1,.5f);
        ScheduledMomentumSGD mom(take(MomentumSGD::create(down.view(),.8f,.5f)),schedule);
        ScheduledRMSProp rms(take(RMSProp::create(down.view(),.8f,0,1e-8f)),schedule);
        verify(mom,down.view(),grad[0].view(),bad.view());verify(rms,down.view(),grad[0].view(),bad.view());
        REQUIRE(scalar(mom.optimizer().velocity())==0 && scalar(rms.optimizer().mean_square())==0);
        auto first=take(mom.step(down.view(),grad[0].view(),std::stop_token{}));
        auto first_rms=take(rms.step(down.view(),grad[0].view(),std::stop_token{}));
        REQUIRE(tensor_test::near(scalar(first.view()),1-.1f*expected) && tensor_test::near(scalar(first_rms.view()),.9f));
        REQUIRE(mom.step_count()==1 && rms.step_count()==1 && mom.next_learning_rate()==.05f && rms.next_learning_rate()==.05f);
        REQUIRE(tensor_test::near(scalar(mom.optimizer().velocity()),expected));
        REQUIRE(tensor_test::near(scalar(rms.optimizer().mean_square()),expected*expected));
        std::stop_source stop;stop.request_stop();
        REQUIRE(!mom.step(first.view(),grad[0].view(),stop.get_token()) && !rms.step(first_rms.view(),grad[0].view(),stop.get_token()));
        REQUIRE(mom.step_count()==1 && rms.step_count()==1 && mom.next_learning_rate()==.05f && rms.next_learning_rate()==.05f);
        auto second=take(mom.step(first.view(),grad[0].view(),std::stop_token{}));
        auto second_rms=take(rms.step(first_rms.view(),grad[0].view(),std::stop_token{}));
        REQUIRE(tensor_test::near(scalar(second.view()),scalar(first.view())-.05f*1.5f*expected) && tensor_test::near(scalar(second_rms.view()),.85f));
        REQUIRE(mom.schedule_state().completed_steps==2 && rms.schedule_state().completed_steps==2 && mom.next_learning_rate()==.025f && rms.next_learning_rate()==.025f);
    }
}
