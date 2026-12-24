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
    auto result=run(registry);
    assert(result.passed==1 && result.failed==1);
    assert(result.tests.size()==2);
}
