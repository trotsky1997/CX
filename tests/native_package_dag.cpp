// SPDX-License-Identifier: Apache-2.0
#include "native_package_dag.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options opt;
    assert(!ordinary_native_dag(opt));
    opt.execution_mode="ordinary-native";
    assert(ordinary_native_dag(opt));
    assert(native_dag_kind_allowed("app","run",true));
    assert(native_dag_kind_allowed("app","build",true));
    assert(native_dag_kind_allowed("test","build",true));
    assert(native_dag_kind_allowed("test","test",true));
    assert(!native_dag_kind_allowed("app","test",true));
    assert(!native_dag_kind_allowed("test","run",true));
    assert(!native_dag_kind_allowed("app","run",false));
    assert(!native_dag_kind_allowed("shared","build",false));
    assert(!native_dag_kind_allowed("static","build",true));
    assert(!native_dag_kind_allowed("app","check",true));
    assert(native_dag_kind_allowed("static","run",false));
    assert(native_dag_compile_option_allowed("includes"));
    assert(native_dag_compile_option_allowed("systemIncludes"));
    assert(native_dag_compile_option_allowed("defines"));
    assert(!native_dag_compile_option_allowed("flags"));
    assert(!native_dag_compile_option_allowed("link"));
    opt.command="test";
    opt.offline=true;
    assert(!native_dag_runner_allowed(opt,"test",true));
    opt.bootstrap_stage="S40";
    assert(native_dag_runner_allowed(opt,"test",true));
    const Json one={{"label","one"},{"arguments",{"arg"}},{"tags",{"cpu"}}};
    const Json cases={{"kind","test"},{"tests",Json::array({one,Json{{"label","two"},{"timeout",5}}})}};
    assert(native_dag_cases_allowed(cases,opt,true));
    assert(!native_dag_cases_allowed(cases,opt,false));
    for (const char* key:{"directory","environment","testRunner","test-runner","sources","output"}) {
        auto bad=cases;
        bad["tests"][0][key]="override";
        assert(!native_dag_cases_allowed(bad,opt,true));
    }
    auto invalid=cases;
    invalid["tests"][1]=one;
    assert(!native_dag_cases_allowed(invalid,opt,true));
    invalid["tests"]=Json::array();
    assert(!native_dag_cases_allowed(invalid,opt,true));
    invalid=cases;
    invalid["testRunner"]=Json{{"kind","cx-test"}};
    assert(!native_dag_cases_allowed(invalid,opt,true));
    assert(!native_dag_runner_allowed(opt,"static",false));
    assert(!native_dag_runner_allowed(opt,"test",false));
    assert(!native_dag_runner_allowed(opt,"app",true));
    opt.strict=true;
    assert(!native_dag_cases_allowed(cases,opt,true));
    assert(!native_dag_runner_allowed(opt,"test",true));
    opt.strict=false;
    opt.offline=false;
    assert(!native_dag_runner_allowed(opt,"test",true));
    opt.offline=true;
    opt.command="build";
    assert(!native_dag_cases_allowed(cases,opt,true));
    assert(!native_dag_runner_allowed(opt,"test",true));
}
