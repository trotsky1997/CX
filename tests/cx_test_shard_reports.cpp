// SPDX-License-Identifier: Apache-2.0
#include "cx/test/merge.hpp"
#include "cx/test/unit.hpp"
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::test;
namespace {
RunResult one(bool passed) {
    Registry tests;
    tests.add_function("shard","same",[&](Context&) { std::cout<<(passed?"pass-shard":"fail-shard"); CX_CHECK(passed); },
        SourceLocation::current());
    RunOptions options; options.capture_output=true; options.seed=passed?1:2;
    return Runner{}.run(tests,options);
}
RunResult stopped() {
    Registry tests; std::stop_source stop; int later=0;
    tests.add_function("shard","same",[&](Context&) { std::cout<<"cancel-shard"; CX_CHECK(true); stop.request_stop(); },
        SourceLocation::current());
    tests.add_function("shard","unlaunched",[&](Context&) { ++later; },SourceLocation::current());
    RunOptions options; options.capture_output=true; options.stop=stop.get_token();
    auto result=Runner{}.run(tests,options); assert(later==0 && result.cancelled && result.tests.size()==1);
    return result;
}
RunResult registration() {
    Registry tests;
    auto body=[](Context&) {};
    assert(tests.add_function("shard","duplicate",body,SourceLocation::current()));
    assert(!tests.add_function("shard","duplicate",body,SourceLocation::current()));
    return Runner{}.run(tests);
}
}
int main(int argc,char** argv) {
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    std::vector<RunShard> shards{{"shared",one(true)},{"shared",one(false)},{"cancel",stopped()},{"registration",registration()}};
    const auto aggregate=aggregate_runs(shards);
    assert(aggregate.result.tests.size()==3 && aggregate.result.passed==2 && aggregate.result.failed==1);
    assert(aggregate.result.cancelled && aggregate.result.exit_code()==2 && aggregate.result.registration_issues.size()==1);
    assert(aggregate.result.error=="test run cancelled");
    assert(aggregate.shard_ranges.size()==4 && aggregate.shard_ranges[2].cancelled);
    assert(aggregate.shard_ranges[3].test_begin==3 && aggregate.shard_ranges[3].test_count==0);
    assert(!aggregate.result.seed && aggregate.shard_ranges[0].seed==1 && aggregate.shard_ranges[1].seed==2);
    for(std::size_t i=0;i<3;++i) {
        assert(aggregate.result.tests[i].info.id=="shard/same" && aggregate.result.tests[i].repetition==0);
        assert(aggregate.result.tests[i].elapsed_ns==shards[i].result.tests[0].elapsed_ns);
        assert(aggregate.result.tests[i].output->stdout_bytes==shards[i].result.tests[0].output->stdout_bytes);
    }
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=aggregate.format(format);
        for(std::size_t i=0;i<3;++i) {
            const auto needle="name=\"shard/same#0@shard"+std::to_string(i)+"\"";
            auto index=xml.find(needle);
            assert(index!=std::string::npos && xml.find(needle,index+1)==std::string::npos);
        }
        assert(xml.find("name=\"cancelled\"")!=std::string::npos);
        assert(xml.find("unlaunched")==std::string::npos);
    }
    assert(aggregate.format(ReportFormat::human).find("Run cancelled")!=std::string::npos);
    if(snapshot) {
        std::cout<<"---JSON---\n"<<aggregate.format(ReportFormat::json)
                 <<"\n---HUMAN---\n"<<aggregate.format(ReportFormat::human)
                 <<"---JUNIT---\n"<<aggregate.format(ReportFormat::junit)
                 <<"---JUNIT-SUITES---\n"<<aggregate.format(ReportFormat::junit_suites)
                 <<"---TAP---\n"<<aggregate.format(ReportFormat::tap);
        return aggregate.result.exit_code();
    }
    std::cout<<"actual ordered shard pass/fail/cancel/reg results retained; XML display identities distinct\n";
}
