// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include "../src/child.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string_view>

using namespace cx;
namespace {
std::optional<string> get(const char* name) {
    const auto* value = std::getenv(name);
    if (value) return string(value);
    return {};
}
Json config(const Json& values) {
    return {{"kind","test"},{"testRunner",{{"kind","cx-test"},{"environment",values}}}};
}
template<class Check> void rejects(Check check) {
    bool rejected = false;
    try { check(); }
    catch (const internal::Failure& error) { rejected = error.code == "test-runner"; }
    assert(rejected);
}
int probe(std::string_view mode) {
    assert(get("CX_ENV_KEEP") == "parent-kept");
    assert(get("CX_ENV_PARENT_REF") == "parent-reference");
    if (mode == "overlay") {
        assert(get("CX_ENV_MODE") == "literal-child");
        assert(get("CX_ENV_ALIAS") == "parent-reference");
        assert(get("CX_ENV_EMPTY") == "");
    } else {
        assert(get("CX_ENV_MODE") == "parent-mode");
        assert(!get("CX_ENV_ALIAS") && !get("CX_ENV_EMPTY"));
    }
    std::cout << "child-" << mode << "-ok\n";
    return 0;
}
}
int main(int argc,char** argv) {
    if (argc == 2) return probe(argv[1]);
    const auto native = config({{"CX_ENV_MODE","literal-child"},
                                {"CX_ENV_ALIAS",{{"from","CX_ENV_PARENT_REF"}}},
                                {"CX_ENV_EMPTY",""}});
    const auto target = cx_test_target(native);
    const Strings expected_names{"CX_ENV_ALIAS","CX_ENV_EMPTY","CX_ENV_MODE"};
    assert(cx_test_environment_names(target) == expected_names);
    const auto public_settings = cx_test_public_settings(native,target);
    assert(public_settings.at("environmentNames") == expected_names);
    assert(!public_settings.contains("environment"));
    assert(public_settings.dump().find("literal-child") == string::npos);
    assert(public_settings.dump().find("parent-reference") == string::npos);
    Options options;
    const auto selected = cx_test_environment(target,options);
    assert(selected.at("CX_ENV_MODE") == "literal-child" &&
           selected.at("CX_ENV_ALIAS") == "parent-reference" &&
           selected.at("CX_ENV_EMPTY").empty());
    assert(get("CX_ENV_MODE") == "parent-mode" && !get("CX_ENV_ALIAS") && !get("CX_ENV_EMPTY"));
    const auto self = std::filesystem::absolute(argv[0]);
    const auto overlay_probe = child::run(self,{"overlay"},{},true,-1,&selected);
    assert(overlay_probe.status == 0 && overlay_probe.out == "child-overlay-ok\n" && overlay_probe.err.empty());
    const auto sibling = child::run(self,{"inherited"},{},true,-1,nullptr);
    assert(sibling.status == 0 && sibling.out == "child-inherited-ok\n" && sibling.err.empty());
    assert(get("CX_ENV_MODE") == "parent-mode" && !get("CX_ENV_ALIAS") && !get("CX_ENV_EMPTY"));
    for (const auto& invalid : {config({{"9INVALID","x"}}),config({{"NAME",1}}),
            config({{"NAME",string("x\0y",3)}}),config({{"NAME",{{"from","BAD=NAME"}}}}),
            config({{"NAME",{{"from","SOURCE"},{"extra",true}}}})})
        rejects([&]{ (void)cx_test_target(invalid); });
    const auto missing = cx_test_target(config({{"NAME",{{"from","CX_ENV_MISSING"}}}}));
    rejects([&]{ (void)cx_test_environment(missing,options); });
    options.isolated = true;
    rejects([&]{ (void)cx_test_environment(target,options); });
    options.isolated = false; options.target_root = "cross";
    rejects([&]{ (void)cx_test_environment(target,options); });
    assert(cx_test_environment(CxTestTarget{},options).empty());
    std::cout << overlay_probe.out << sibling.out
              << "parent-preserved; aliases resolved at launch; metadata names only; invalid/missing/mode rejected\n";
}
