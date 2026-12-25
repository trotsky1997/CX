// SPDX-License-Identifier: Apache-2.0
#include "cx/core/bounded.hpp"
#include "cx/test/error_assertions.hpp"
#include "cx/test/fixture_hooks.hpp"
#include "cx/test/runner_main.hpp"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>
#include <string>
using namespace cx::test;
namespace {
struct Counts { int opened=0,closed=0,live=0; };
struct Resource final : Fixture {
    Counts& counts; bool ready=false;
    explicit Resource(Counts& c):counts(c) { std::cout<<"construct;"; }
    ~Resource() override { assert(!ready); std::cout<<"destroy;"; }
    void set_up(Context&) override {
        assert(!ready && counts.live==0);
        ready=true; ++counts.opened; ++counts.live; std::cout<<"setup;";
    }
    void body(Context&) override { assert(false && "scoped parameter callback replaces body"); }
    void tear_down(Context&) override {
        assert(ready && counts.live==1);
        ready=false; ++counts.closed; --counts.live; std::cout<<"teardown;";
    }
};
using Path=std::array<cx::ContextEntry,2>;
Path expected_path() { return {{{cx::ContextKey::stage,2},{cx::ContextKey::item_index,7}}}; }
auto overflow_context() {
    const auto actual=cx::try_add(std::numeric_limits<int>::max(),1);
    assert(!actual.has_value());
    auto error=cx::with_context(actual.error(),{cx::ContextKey::stage,2});
    assert(error.push_context({cx::ContextKey::item_index,7}));
    return cx::Result<int,decltype(error)>(std::unexpected(error));
}
void fixtures(Registry& tests,Counts& counts) {
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("valid",0); cases.emplace_back("mismatch",1);
    cases.emplace_back("truncated",2); cases.emplace_back("value",3);
    assert(add_scoped_parameterized<int>(tests,"typed","domain",std::move(cases),
        [&]{return std::make_unique<Resource>(counts);},
        [](Context& c,Fixture& fixture,const int& mode) {
            assert(static_cast<Resource&>(fixture).ready); std::cout<<"body;";
            if(mode==3) {
                auto value=cx::try_add(1,2); assert(value && *value==3);
                require_has_error(c,value,"actual success is not error");
                std::cout<<"unreachable-value";
                return;
            }
            if(mode==2) {
                auto failed=cx::try_add(std::numeric_limits<int>::max(),1); assert(!failed);
                cx::ErrorContext<cx::Error,1> error(failed.error());
                assert(error.push_context({cx::ContextKey::stage,2}));
                assert(!error.push_context({cx::ContextKey::item_index,7}) && error.truncated());
                cx::Result<int,decltype(error)> actual{std::unexpected(std::move(error))};
                const std::array prefix{cx::ContextEntry{cx::ContextKey::stage,2}};
                check_error_path(c,actual,prefix,"truncated path rejected");
                std::cout<<"after-truncated;";
                return;
            }
            const auto actual=overflow_context();
            auto path=expected_path();
            if(mode==1) {
                check_error_code(c,actual,"cx.core.out_of_range","wrong-code");
                std::cout<<"after-code;";
                path[1].value=8;
                require_error_path(c,actual,path,"wrong-path");
                std::cout<<"unreachable-path";
                return;
            }
            require_has_error(c,actual,"actual overflow");
            check_error_code(c,actual,"cx.core.overflow","real-code");
            check_error_path(c,actual,path,"real-path");
            auto matcher=error_path_is(path); path[1].value=8;
            check_that(c,actual,matcher,"owned-path-matcher");
            check_that(c,actual.error(),error_code_is("cx.core.overflow"),"root-code-matcher");
            std::cout<<"verified-error;";
        },SourceLocation::current(),{"structured"}));
}
}
int main(int argc,char** argv) {
    Counts counts; Registry tests; fixtures(tests,counts);
    if(argc>1) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.selected==4 && actual.passed==1 && actual.failed==3 && actual.skipped==0);
    assert(counts.opened==4 && counts.closed==4 && counts.live==0);
    for(const auto& row:actual.tests) {
        assert(row.output->stdout_bytes.starts_with("construct;setup;body;") && row.output->stdout_bytes.ends_with("teardown;destroy;"));
        assert(row.teardown_completed && !row.events.empty());
        if(row.info.name.ends_with("mismatch")) {
            assert(row.events.size()==2 && !row.events[0].fatal && row.events[1].fatal);
            assert(row.events[0].message.find("cx.core.overflow")!=std::string::npos);
            assert(row.events[1].message=="error context path differs at frame 1");
        } else if(row.info.name.ends_with("truncated")) {
            assert(row.events.size()==1 && row.events[0].message=="error context path is truncated");
        } else if(row.info.name.ends_with("value")) {
            assert(row.events.size()==1 && row.events[0].fatal && row.events[0].message=="expected an error result, got a value");
        } else assert(row.events.size()==5 && row.status==Status::passed);
    }
    std::cout<<"actual structured arithmetic code/path, owned expectations, scoped setup/teardown after fatal and nonfatal failures\n";
}
