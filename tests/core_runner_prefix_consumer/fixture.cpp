// SPDX-License-Identifier: Apache-2.0
#include <cx/test_unit.hpp>
#include <iostream>
#include <stdexcept>
using namespace cx::test;
struct Worker : Fixture {
    void set_up(Context&) override {std::cout<<"setup;";}
    void body(Context&) override {std::cout<<"body;";CX_CHECK(false);std::cout<<"after-check;";CX_REQUIRE(false);std::cout<<"after-require;";}
    void tear_down(Context&) override {std::cout<<"teardown;";}
};
int main(int argc,char** argv) {
    Registry registry;
    registry.add_function("ci","pass file",[](Context&){std::cout<<"pass;";CX_CHECK(6*7==42);},{},{"fs"});
    registry.add_function("ci","skip",[](Context&){CX_SKIP("backend absent");});
    registry.add_function("ci","typed comparison",[](Context& c){
        check_that(c,7,less_than(4),"version ceiling");
        check_that(c,[]{throw std::runtime_error("ok");},throws_as<std::runtime_error>(),"expected error");
        check_that(c,[]{throw 1;},throws_as<std::runtime_error>(),"wrong exception");
    });
    TestCase row{{"ci","failure",{},SourceLocation::current(),{"fs"}},[]{return std::make_unique<Worker>();}};
    registry.add(std::move(row));
    return run_main(registry,argc,argv,std::cout,std::cerr);
}
