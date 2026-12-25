// SPDX-License-Identifier: Apache-2.0
#include "cx/test/unit.hpp"
#include "cx/test/report.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace cx::test;
namespace {
bool throwing_predicate() { throw std::runtime_error("predicate exception"); }
CX_TEST("suite/path","pass c%") {
    int times=0;
    CX_CHECK(++times==1);
    CX_CHECK(6*7==42);
    CX_CHECK(2<3);
    std::cout<<"actual-pass";
}
const Registrar tagged("suite/path","nonfatal a %",TestFunction([](Context&) {
    CX_CHECK(2>3);
    std::cout<<"after-false;";
    CX_CHECK(throwing_predicate());
    std::cout<<"after-throwing-check";
}),SourceLocation::current(),{"fast","literal.*"});
CX_TEST("suite/path","fatal") {
    CX_REQUIRE(2>3);
    std::cout<<"unreachable-fatal";
}
CX_TEST("suite/path","uncaught") {
    throw std::runtime_error("uncaught body");
}
CX_TEST("suite/path","skip") {
    CX_SKIP("ordinary unavailable");
}
RunResult invalid_run() {
    Registry invalid; int bodies=0;
    auto body=[&](Context&) { ++bodies; };
    assert(invalid.add_function("invalid","duplicate",body,SourceLocation::current()));
    assert(!invalid.add_function("invalid","duplicate",body,SourceLocation::current()));
    assert(!invalid.add_function("invalid","empty tag",body,SourceLocation::current(),{""}));
    TestCase wrong{{"invalid","wrong id","not-canonical",SourceLocation::current(),{}},
                   []{return std::unique_ptr<Fixture>{};}};
    assert(!invalid.add(std::move(wrong)));
    auto result=Runner{}.run(invalid);
    assert(result.exit_code()==2 && result.tests.empty() && result.registration_issues.size()==3 && bodies==0);
    return result;
}
}
int main(int argc,char** argv) {
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    const bool invalid=argc==2 && std::string(argv[1])=="--fixture-invalid";
    if(invalid) {
        const auto run=invalid_run();
        std::cout<<format_report(run,ReportFormat::json);
        return run.exit_code();
    }
    if(argc>1 && !snapshot) return run_main(registry(),argc,argv,std::cout,std::cerr);
    const auto list=registry().list();
    assert(list.size()==5 && registry().issues().empty());
    for(const auto& item:list) assert(item.id==stable_id(item.suite,item.name) && item.source.line>0);
    RunOptions options; options.capture_output=true;
    const auto run=Runner{}.run(registry(),options);
    assert(run.selected==5 && run.passed==1 && run.failed==3 && run.skipped==1 && run.exit_code()==1);
    for(const auto& row:run.tests) {
        assert(row.setup_completed && row.teardown_completed);
        if(row.info.name=="pass c%") {
            assert(row.info.id=="suite%2Fpath/pass%20c%25" && row.events.size()==3 && row.events[0].passed);
        } else if(row.info.name=="nonfatal a %") {
            assert(row.info.tags==std::vector<std::string>({"fast","literal.*"}));
            assert(row.events.size()==2 && !row.events[0].fatal && !row.events[1].fatal);
            assert(row.events[1].message.find("predicate exception")!=std::string::npos);
            assert(row.output->stdout_bytes=="after-false;after-throwing-check");
        } else if(row.info.name=="fatal") {
            assert(row.events.size()==1 && row.events[0].fatal && !row.body_completed && row.output->stdout_bytes.empty());
        } else if(row.info.name=="uncaught") {
            assert(row.events[0].kind==EventKind::exception && row.events[0].source.file.empty() && row.events[0].source.line==0);
        } else if(row.info.name=="skip") {
            assert(row.events[0].kind==EventKind::skip && row.status==Status::skipped);
        }
    }
    assert(!active_context());
    const auto blocked=invalid_run();
    if(snapshot) {
        std::cout<<format_report(run,ReportFormat::json);
        return run.exit_code();
    }
    std::cout<<"actual static and tagged registry, exact stable IDs, single evaluation, nonfatal/fatal/skip/uncaught, invalid registrations blocked\n";
}
