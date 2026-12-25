// SPDX-License-Identifier: Apache-2.0
#include "cx/test/logging.hpp"
#include "cx/test/jsonl_report.hpp"
#include "cx/logging/sinks.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
using namespace cx;
using namespace cx::test;
namespace {
template<class T> const T& field(const logging::Event& event,const std::string& name) {
    for(const auto& item:event.fields) if(item.name==name) return std::get<T>(item.value);
    throw std::runtime_error("missing typed field");
}
RunResult mixed_run() {
    Registry tests;
    tests.add_function("logging","pass",[](Context&) { CX_CHECK(true); },SourceLocation::current());
    tests.add_function("logging","fail",[](Context&) { CX_CHECK(false); },SourceLocation::current());
    tests.add_function("logging","skip",[](Context&) { CX_SKIP("local skip"); },SourceLocation::current());
    RunOptions options; options.repeat=2;
    return Runner{}.run(tests,options);
}
RunResult cancelled_run() {
    Registry tests; std::stop_source stop; int later=0;
    tests.add_function("logging","a-stop",[&](Context&) { CX_CHECK(true); stop.request_stop(); },SourceLocation::current());
    tests.add_function("logging","b-later",[&](Context&) { ++later; },SourceLocation::current());
    RunOptions options; options.stop=stop.get_token();
    auto result=Runner{}.run(tests,options);
    assert(result.cancelled && result.passed==1 && result.failed==0 && later==0);
    return result;
}
RunResult registration_run() {
    Registry tests; int calls=0;
    auto body=[&](Context&) { ++calls; };
    assert(tests.add_function("logging","duplicate",body,SourceLocation::current()));
    assert(!tests.add_function("logging","duplicate",body,SourceLocation::current()));
    auto result=Runner{}.run(tests);
    assert(result.registration_issues.size()==1 && calls==0);
    return result;
}
RunResult healthy_run() {
    Registry tests;
    tests.add_function("logging","good",[](Context&) { CX_CHECK(true); },SourceLocation::current());
    return Runner{}.run(tests);
}
void check(const std::string& name,const RunResult& run,std::size_t full_count,std::size_t error_count,bool snapshot) {
    const auto before=format_jsonl_report(run);
    auto memory=std::make_shared<logging::MemorySink>(64);
    std::ostringstream logs,errors;
    logging::Logger logger(logging::Level::trace);
    assert(logger.add_sink(memory));
    assert(logger.add_sink(std::make_shared<logging::StreamSink>(logs,logging::Format::json_lines)));
    auto result=log_run_result(logger,run);
    assert(result.ok() && result.emitted==full_count);
    auto observed=memory->snapshot();
    assert(observed.size()==full_count && observed.front().category=="cx.test.run");
    const auto& summary=observed.front();
    assert(summary.level==(run.ok()?logging::Level::info:logging::Level::error));
    assert(field<bool>(summary,"ok")==run.ok() && field<bool>(summary,"cancelled")==run.cancelled);
    assert(field<std::uint64_t>(summary,"exit_code")==static_cast<std::uint64_t>(run.exit_code()));
    assert(field<std::uint64_t>(summary,"elapsed_ns")==run.elapsed_ns);
    std::size_t index=0;
    for(const auto& event:observed) if(event.category=="cx.test.case") {
        const auto& test=run.tests.at(index++);
        assert(field<std::string>(event,"case_id")==test.info.id);
        assert(field<std::uint64_t>(event,"repetition")==test.repetition);
        assert(field<std::uint64_t>(event,"elapsed_ns")==test.elapsed_ns);
        assert(event.source.file==test.info.source.file && event.source.line==test.info.source.line);
    }
    assert(index==run.tests.size());
    logging::Logger error_logger(logging::Level::error);
    assert(error_logger.add_sink(std::make_shared<logging::StreamSink>(errors,logging::Format::json_lines)));
    const auto filtered=log_run_result(error_logger,run);
    assert(filtered.ok() && filtered.emitted==error_count);
    assert(format_jsonl_report(run)==before); // Logging did not modify the actual observation.
    std::cout<<name<<" full="<<full_count<<" error-only="<<error_count<<" exit="<<run.exit_code()
             <<" cancelled="<<run.cancelled<<" unchanged=1\n";
    if(snapshot) {
        std::cout<<"---"<<name<<"---\n---REPORT---\n"<<before
                 <<"---LOG---\n"<<logs.str()<<"---ERROR---\n"<<errors.str()<<"---END---\n";
    }
}
}
int main(int argc,char** argv) {
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    const auto mixed=mixed_run();
    assert(mixed.tests.size()==6 && mixed.passed==2 && mixed.failed==2 && mixed.skipped==2);
    check("mixed",mixed,11,5,snapshot);
    check("cancelled",cancelled_run(),3,2,snapshot);
    check("registration",registration_run(),2,2,snapshot);
    check("healthy",healthy_run(),2,0,snapshot);
}
