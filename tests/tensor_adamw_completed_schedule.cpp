// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/scheduled_adamw.hpp>
#include <limits>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float value(TensorView v){return take(read_f32(v,Shape{0}));}
int main(){
    auto p=tensor_test::make({1},{2}),g=tensor_test::make({1},{1}),two=tensor_test::make({1},{2}),bad=tensor_test::make({1},{std::numeric_limits<float>::infinity()});
    auto optimizer=take(AdamW::create(p.view(),.2f,0,0,1e-8f,.1f));
    REQUIRE(!optimizer.step(p.view(),g.view(),-1));REQUIRE(optimizer.step_count()==0);
    REQUIRE(value(optimizer.first_moment())==0 && value(optimizer.second_moment())==0);
    auto overridden=take(optimizer.step(p.view(),g.view(),.5f));
    REQUIRE(optimizer.step_count()==1 && tensor_test::near(value(overridden.view()),1.4f));
    REQUIRE(value(optimizer.first_moment())==1 && value(optimizer.second_moment())==1);
    auto default_rate=take(optimizer.step(overridden.view(),g.view()));
    REQUIRE(optimizer.step_count()==2 && tensor_test::near(value(default_rate.view()),1.172f));
    ScheduledAdamW scheduled(std::move(optimizer),OptimizerSchedule::step(.4f,1,.5f));
    REQUIRE(scheduled.step_count()==2 && scheduled.next_learning_rate()==.1f);
    std::stop_source stop;stop.request_stop();auto cancelled=scheduled.step(default_rate.view(),two.view(),stop.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled);
    REQUIRE(!scheduled.step(default_rate.view(),bad.view(),std::stop_token{}));
    REQUIRE(scheduled.step_count()==2 && scheduled.next_learning_rate()==.1f && scheduled.schedule_state().completed_steps==2);
    REQUIRE(value(scheduled.optimizer().first_moment())==1 && value(scheduled.optimizer().second_moment())==1);
    auto step=take(scheduled.step(default_rate.view(),two.view(),std::stop_token{}));
    REQUIRE(tensor_test::near(value(step.view()),1.06028f) && scheduled.step_count()==3 && scheduled.next_learning_rate()==.05f);
    REQUIRE(value(scheduled.optimizer().first_moment())==2 && value(scheduled.optimizer().second_moment())==4);
    auto wrong_shape=tensor_test::make({2},{1,2});
    REQUIRE(!scheduled.step(step.view(),wrong_shape.view(),std::stop_token{}));
    REQUIRE(scheduled.step_count()==3 && scheduled.next_learning_rate()==.05f &&
        value(scheduled.optimizer().first_moment())==2 && value(scheduled.optimizer().second_moment())==4);
    auto next=take(scheduled.step(step.view(),g.view(),std::stop_token{}));
    REQUIRE(tensor_test::near(value(next.view()),1.0049786f) && scheduled.step_count()==4 && scheduled.next_learning_rate()==.025f);
    REQUIRE(value(scheduled.optimizer().first_moment())==1 && value(scheduled.optimizer().second_moment())==1);
}
