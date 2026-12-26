// SPDX-License-Identifier: Apache-2.0
// Compatibility source intentionally includes the legacy JSON scenario adapter.
// cx-test's unit.hpp/unit.cpp themselves have no dependency on that adapter/JSON.
#include "cx/test.hpp"
#include <iostream>
#include "cx/test/unit.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <sstream>
#include <stdexcept>

namespace {
struct Capture {
    std::ostringstream output;
    std::streambuf* previous = std::cout.rdbuf(output.rdbuf());
    ~Capture() { std::cout.rdbuf(previous); }
};
void add_native(cx::test::Registry& registry) {
    using namespace cx::test;
    assert(registry.add_function("Compatibility","legacy-in-native",[](Context& c){
        char program[]="legacy",label[]="sample",sample[]="{\"value\":42,\"want\":42}",entry[]="legacy_answer";
        char* args[]{program,label,sample,entry};
        unsigned calls=0;
        auto status=cx::scenario(4,args,"legacy_answer",[&](const cx::json& value){
            ++calls; return value.at("value");
        });
        c.check(status==0 && calls==1,"legacy callback and result framed inside native capture");
        c.check(cx::value_matches(cx::json(42),cx::json(42),0.),"legacy criterion and new Context coexist");
    },SourceLocation::current(),{"compat"}));
    assert(registry.add_function("Compatibility","native-failure",[](Context& c){
        c.check(false,"ordinary native failure",SourceLocation{"compat.cpp","body",42,3},"native assertion remains independent");
    },SourceLocation::current(),{"compat"}));
}
}
int main(int argc,char** argv) {
    if(argc==4 && std::string_view(argv[1])=="sample"){
        return cx::scenario(argc,argv,"legacy_answer",[](const cx::json& value){
            std::cerr<<"callback executed\n"; return value.at("value");
        });
    }
    if(argc>1){
        cx::test::Registry registry; add_native(registry);
        return cx::test::run_main(registry,argc,argv,std::cout,std::cerr);
    }
    try {
        char program[] = "legacy-scenario", label[] = "sample", sample[] = "{\"value\":42,\"want\":42}";
        char entry[] = "legacy_answer";
        char* arguments[]{program, label, sample, entry};
        std::string text;
        int status;
        {
            Capture capture;
            status = cx::scenario(4, arguments, "legacy_answer", [](const cx::json& value) { return value.at("value"); });
            text = capture.output.str();
        }
        if (status != 0 || !text.starts_with("CX_RESULT ")) throw std::runtime_error("legacy scenario entry/result framing changed");
        const auto legacy_result = cx::json::parse(text.substr(std::string("CX_RESULT ").size()));
        if (legacy_result.at("actual") != 42) throw std::runtime_error("legacy scenario lost its actual value");

        // Entry mismatch rejects before invoking any JSON check callback.
        unsigned calls = 0;
        {
            Capture capture;
            status = cx::scenario(4, arguments, "wrong_entry", [&](const cx::json&) {
                ++calls;
                return cx::json(7);
            });
            if (status != 2 || calls != 0 || !capture.output.str().empty())
                throw std::runtime_error("legacy wrong entry must not execute or emit CX_RESULT");
        }
        // A legitimate value mismatch returns 1 but preserves the actual result.
        {
            Capture capture;
            status = cx::scenario(4, arguments, "legacy_answer", [&](const cx::json&) {
                ++calls;
                return cx::json(7);
            });
            text = capture.output.str();
        }
        if (status != 1 || calls != 1 || !text.starts_with("CX_RESULT "))
            throw std::runtime_error("legacy mismatch lost its actual result framing");
        const auto mismatch = cx::json::parse(text.substr(std::string("CX_RESULT ").size()));
        if (mismatch.at("actual") != 7)
            throw std::runtime_error("legacy mismatch lost its actual value");
        cx::test::Registry registry;
        registry.add_function("compatibility", "legacy and unit headers", [](cx::test::Context& context) {
            context.check(cx::value_matches(cx::json(42), cx::json(42), 0.), "legacy criterion and new context coexist");
        });
        const auto unit = cx::test::run(registry);
        if (unit.passed != 1 || !unit.ok()) throw std::runtime_error("new registry failed after the legacy adapter");
        cx::test::Registry instrumented; add_native(instrumented);
        cx::test::RunOptions opts; opts.capture_output=true;
        const auto actual=cx::test::run(instrumented,opts);
        assert(actual.passed==1 && actual.failed==1 && actual.tests.size()==2);
        assert(actual.tests[0].output->stdout_bytes=="CX_RESULT {\"actual\":42}\n");
        assert(actual.tests[0].events.size()==2 && actual.tests[1].events.size()==1);
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
