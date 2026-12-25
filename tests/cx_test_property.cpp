#include <cx/test/property.hpp>
#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx::test;
    PropertyRandom first(42), second(42);
    for (int index=0; index<32; ++index) assert(first.next()==second.next());

    Registry registry;
    assert(registry.add_function("property","success",[](Context& ctx) {
        auto generate=[](PropertyRandom& random,std::size_t) { return random.below(100); };
        assert(check_property(ctx,generate,[](auto n) { return n<100; },{42,20,0}));
    }));
    assert(registry.add_function("property","failure",[](Context& ctx) {
        auto generate=[](PropertyRandom&,std::size_t) { return 25; };
        auto shrink=[](int value) { return value>0?std::vector<int>{value/2}:std::vector<int>{}; };
        auto display=[](int value) { return std::to_string(value); };
        assert(!check_property(ctx,generate,[](int value){ return value<3; },{9,1,8},shrink,display));
    }));
    std::vector<std::size_t> generated;
    std::vector<int> evaluated, shrink_inputs, described;
    assert(registry.add_function("property","bounded-shrink",[&](Context& ctx) {
        auto generate=[&](PropertyRandom&,std::size_t trial) {
            generated.push_back(trial);
            return trial == 0 ? 2 : 10;
        };
        auto predicate=[&](int value) {
            evaluated.push_back(value);
            return value < 5;
        };
        auto shrink=[&](int value) {
            shrink_inputs.push_back(value);
            return std::vector<int>{0, value - 1}; // passing candidate first
        };
        auto display=[&](int value) {
            described.push_back(value);
            return std::to_string(value);
        };
        assert(!check_property(ctx,generate,predicate,{77,5,3},shrink,display));
    }));
    std::size_t no_shrink_calls=0;
    assert(registry.add_function("property","zero-shrink",[&](Context& ctx) {
        auto shrink=[&](int) { ++no_shrink_calls; return std::vector<int>{0}; };
        assert(!check_property(ctx,[](PropertyRandom&,std::size_t){ return 7; },
            [](int value){ return value < 5; },{8,1,0},shrink,
            [](int value){return std::to_string(value);}));
    }));
    // Zero trials is a caller error; neither generator nor predicate runs.
    std::size_t invalid_callbacks=0;
    assert(registry.add_function("property","invalid-trials",[&](Context& ctx) {
        assert(!check_property(ctx,[&](PropertyRandom&,std::size_t){++invalid_callbacks; return 1;},
            [&](int){++invalid_callbacks; return true;},{1,0,10}));
    }));
    auto result=run(registry);
    assert(result.passed==1 && result.failed==4);
    assert(result.tests.size()==5);
    assert((generated==std::vector<std::size_t>{0,1}));
    assert((evaluated==std::vector<int>{2,10,0,9,0}));
    assert((shrink_inputs==std::vector<int>{10,9}));
    assert((described==std::vector<int>{9}));
    assert(no_shrink_calls==0);
    assert(invalid_callbacks==0);
    bool bounded=false, zero=false, invalid=false;
    for(const auto& test:result.tests){
        if(test.info.name=="bounded-shrink"){
            assert(test.status==Status::failed && test.events.size()==1);
            assert(test.events[0].message=="seed=77 trial=1 shrink_attempts=3 counterexample=9");
            bounded=true;
        }else if(test.info.name=="zero-shrink"){
            assert(test.status==Status::failed && test.events.size()==1);
            assert(test.events[0].message=="seed=8 trial=0 shrink_attempts=0 counterexample=7");
            zero=true;
        }else if(test.info.name=="invalid-trials"){
            assert(test.status==Status::failed && test.events.size()==1);
            assert(test.events[0].message=="property requires at least one trial");
            invalid=true;
        }
    }
    assert(bounded && zero && invalid);
}
