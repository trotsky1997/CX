// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_module.hpp"
#include <cassert>
using namespace cx;
int main(){
    Plan plan;plan.target.id="linux-x64";plan.roots={"app"};Node app;app.id="app";
    app.cfg=Json::parse(R"({"cpp":23,"native":{"kind":"app","modules":true,"sdkComponent":"modules","sources":["main.cpp"]}})");
    plan.nodes["app"]=app;
    Options opt;opt.command="run";opt.offline=true;opt.execution_mode="ordinary-module";
    assert(native_sdk_module_requested(plan));assert(native_sdk_module_application(plan,opt).source=="main.cpp");
    auto reject=[&](Plan p,Options o){try{(void)native_sdk_module_application(p,o);assert(false);}catch(const internal::Failure& e){assert(e.code=="module");}};
    auto bad=plan;bad.nodes["app"].cfg["cpp"]=26;reject(bad,opt);
    bad=plan;bad.nodes["app"].deps={"unproved"};reject(bad,opt);
    bad=plan;bad.nodes["app"].cfg["native"]["modules"]=false;reject(bad,opt);
    bad=plan;bad.target.id="linux-arm64";reject(bad,opt);
    auto wrong=opt;wrong.execution_mode="compile";reject(plan,wrong);
    wrong=opt;wrong.offline=false;reject(plan,wrong);
    wrong=opt;wrong.command="check";reject(plan,wrong);
}
