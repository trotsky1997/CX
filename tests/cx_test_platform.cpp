// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include "../src/child.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <string_view>
using namespace cx;
namespace {
Json config(const Json& values) {
    return {{"kind","test"},{"testRunner",{{"kind","cx-test"},{"platform",values}}}};
}
template<class Check> void rejects(Check check) {
    bool rejected=false;
    try { check(); } catch(const internal::Failure& e) { rejected=e.code=="test-runner"; }
    assert(rejected);
}
}
int main(int argc,char** argv) {
    if(argc==2) { std::cout << "actual-selected-body:" << argv[1] << '\n'; return 0; }
    const Machine linux_target{"linux-x64","linux","x86_64","gnu"};
    const Machine windows_target{"windows-x64-msvc","windows","x86_64","msvc"};
    const auto chosen=cx_test_target(config({{"os",{"linux","macos"}},{"arch",{"x86_64"}},{"abi",{"gnu"}}}));
    const auto rejected=cx_test_target(config({{"os",{"windows"}}}));
    assert(cx_test_platform_exclusion(chosen,linux_target).empty());
    assert(cx_test_platform_exclusion(chosen,windows_target)=="excluded by cx-test platform abi: msvc");
    assert(cx_test_platform_exclusion(rejected,linux_target)=="excluded by cx-test platform os: linux");
    assert(cx_test_platform_exclusion(CxTestTarget{},linux_target).empty());
    assert(cx_test_platform_exclusion(cx_test_target(config(Json::object())),linux_target).empty());
    const Machine arm{"linux-arm64","linux","aarch64","gnu"};
    assert(cx_test_platform_exclusion(chosen,arm)=="excluded by cx-test platform arch: aarch64");
    for(const auto& bad : {config("linux"),config({{"os",Json::array()}}),config({{"os",{"Linux"}}}),
                          config({{"arch",{"x64"}}}),config({{"cpu",{"x86_64"}}}),config({{"abi",{42}}})})
        rejects([&]{ (void)cx_test_target(bad); });
    int launched=0, excluded=0;
    for(const auto& [name,target]:std::vector<std::pair<string,CxTestTarget>>{{"local",chosen},{"foreign",rejected}}) {
        const auto reason=cx_test_platform_exclusion(target,linux_target);
        if(!reason.empty()) { ++excluded; std::cout << name << ':' << reason << '\n'; continue; }
        const auto result=child::run(std::filesystem::absolute(argv[0]),{name},{},true,-1,nullptr);
        assert(result.status==0 && result.out=="actual-selected-body:local\n" && result.err.empty());
        ++launched; std::cout << result.out;
    }
    assert(launched==1 && excluded==1);
    std::cout << "actual-launches=1 excluded=1 invalid-configs=6\n";
}
