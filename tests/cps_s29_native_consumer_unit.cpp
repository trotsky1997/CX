// SPDX-License-Identifier: Apache-2.0
#include "cps_consumer.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;

int main() {
    unsigned cases=0;
    auto check=[&](bool yes,const char* label){if(!yes)throw std::runtime_error(label);++cases;};
    auto reject=[&](auto fn,const char* label) {
        try {fn();} catch(const internal::Failure& f) {
            check(f.code=="cps" && f.evidence.at("code")=="installed-inputs",label);return;
        }
        throw std::runtime_error(label);
    };
    const Path prefix="/fixture/installed";
    const string header="/fixture/installed/include/cps.hpp";
    const string archive="/fixture/installed/lib/libcps.a";
    const Json proof={{"scope","native-cps-installed-v1"},{"prefix",u8(prefix)},{"bodySafety","unproved"},
        {"headers",Strings{header}},{"archives",Strings{archive}},{"includeDirectories",Strings{"/fixture/installed/include"}},
        {"definitions",Strings{"CPS_AVAILABLE=1"}}};
    Plan plan;
    plan.root="/fixture/project";plan.order={"leaf","app"};plan.roots={"app"};
    plan.nodes.emplace("leaf",Node{"leaf","leaf",prefix,false,{{"installedCps",{{"nativeMaterial",proof}}}},{},{}});
    plan.nodes.emplace("app",Node{"app","app",plan.root,false,Json::object(),{"leaf"},{}});
    const auto& app=plan.nodes.at("app");
    check(native_cps_archive_inputs(plan)==Strings{archive},"ordered real leaf archive projection");
    check(native_cps_materials(plan)==Json::array({proof}),"actual material reporting");
    Strings args{"-c"};
    native_cps_compile_arguments(args,plan,app,false);
    check(args==Strings{"-c","-I","/fixture/installed/include","-DCPS_AVAILABLE=1"},"selected compile projection");
    Json facts={{"complete",true},{"cacheable",true},{"inputs",Json::array({{{"path",header}},{{"path","/fixture/project/main.cpp"}}})}};
    native_cps_validate_tu_inputs(plan,app,facts,false);++cases;
    auto extra=facts;extra["inputs"].push_back({{"path","/fixture/installed/include/undeclared.hpp"}});
    reject([&]{native_cps_validate_tu_inputs(plan,app,extra,false);},"unselected installed header rejected");
    auto escaped=facts;escaped["inputs"].push_back({{"path","/fixture/installed/../outside.hpp"}});
    reject([&]{native_cps_validate_tu_inputs(plan,app,escaped,false);},"lexical escape rejected");
    auto incomplete=facts;incomplete["complete"]=false;
    reject([&]{native_cps_validate_tu_inputs(plan,app,incomplete,false);},"incomplete actual probe refused");
    incomplete=facts;incomplete["cacheable"]=false;
    reject([&]{native_cps_validate_tu_inputs(plan,app,incomplete,false);},"unproved changing input refused");
    auto hidden=plan;hidden.nodes.at("app").deps.clear();
    Strings no_args;
    native_cps_compile_arguments(no_args,hidden,hidden.nodes.at("app"),false);
    check(no_args.empty(),"unselected leaf no compile arguments");
    reject([&]{native_cps_validate_tu_inputs(hidden,hidden.nodes.at("app"),facts,false);},"unreachable leaf material refused");
    auto dev=hidden;dev.nodes.at("app").dev_deps={"leaf"};
    native_cps_compile_arguments(no_args,dev,dev.nodes.at("app"),false);
    check(no_args.empty(),"dev leaf not used for normal compile");
    native_cps_compile_arguments(no_args,dev,dev.nodes.at("app"),true);
    check(no_args==Strings{"-I","/fixture/installed/include","-DCPS_AVAILABLE=1"},"selected dev leaf compile args");
    native_cps_validate_tu_inputs(dev,dev.nodes.at("app"),facts,true);++cases;
    auto duplicate=plan;duplicate.order.insert(duplicate.order.begin(),"other");
    duplicate.nodes.emplace("other",Node{"other","other",prefix,false,{{"installedCps",{{"nativeMaterial",proof}}}},{},{}});
    check(native_cps_archive_inputs(duplicate)==Strings{archive},"same physical link argument once");
    Plan source_only;source_only.nodes.emplace("app",app);
    source_only.nodes.at("app").deps.clear();
    native_cps_validate_tu_inputs(source_only,source_only.nodes.at("app"),incomplete,false);++cases;
    check(native_cps_materials(source_only).empty(),"source-only report remains absent");
    std::cout<<"CPS_S29_NATIVE_CONSUMER_UNIT_PASS cases="<<cases<<"\n";
}
