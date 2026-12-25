// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <stop_token>
#include <string>
#include <vector>
import cx.test;
namespace {
using namespace cx::test;
void jsonl_shards(Context& c) {
    auto run_one=[&](bool pass,unsigned seed,unsigned repeat) {
        Registry tests;
        c.require(tests.add_function("shard","same",[&](Context& local){local.check(pass,pass?"actual pass":"actual fail");}),"register real shard");
        RunOptions options; options.seed=seed; options.repeat=repeat;
        return Runner{}.run(tests,options);
    };
    auto empty_cancelled=[&] {
        Registry tests;
        c.require(tests.add_function("shard","not started",[](Context&){throw 7;}),"register later");
        std::stop_source source; source.request_stop();
        RunOptions options; options.stop=source.get_token(); options.seed=77;
        return Runner{}.run(tests,options);
    };
    auto registration=[&] {
        Registry tests;
        auto body=[](Context&){throw 8;};
        c.require(tests.add_function("shard","duplicate",body),"first registration");
        c.require(!tests.add_function("shard","duplicate",body),"duplicate refusal");
        return Runner{}.run(tests);
    };
    std::vector<RunShard> shards{
        {"shared \"label\"\n",run_one(true,0,2)},
        {"shared \"label\"\n",run_one(false,5,1)},
        {"empty cancelled",empty_cancelled()},
        {"registration",registration()}
    };
    auto aggregate=aggregate_runs(shards);
    c.require(aggregate.result.tests.size()==3 && aggregate.result.passed==2 && aggregate.result.failed==1 &&
        aggregate.result.cancelled && aggregate.result.registration_issues.size()==1 && aggregate.result.exit_code()==2,"actual aggregate");
    c.require(aggregate.shard_ranges.size()==4 && aggregate.shard_ranges[2].test_begin==3 && aggregate.shard_ranges[2].test_count==0,"zero-width cancelled shard");
    const auto jsonl=aggregate.format(ReportFormat::jsonl);
    const auto plain=format_report(aggregate.result,ReportFormat::jsonl);
    c.check(jsonl.find("\"type\":\"shard\",\"shard_index\":0")!=std::string::npos,"explicit ordinal shard record");
    c.check(plain.find("\"type\":\"shard\"")==std::string::npos,"unaggregated report unchanged");
    std::cout<<"JSON-BEGIN\n"<<aggregate.format(ReportFormat::json)
      <<"\nJSONL-BEGIN\n"<<jsonl<<"PLAIN-BEGIN\n"<<plain;
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","jsonl-shards",jsonl_shards))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
