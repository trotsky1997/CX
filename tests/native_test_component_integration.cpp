// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_backend.hpp"
#include "../src/msvc_test.hpp"
#include <cx/test/runner_main.hpp>
#include <cassert>
#include <sstream>
using namespace cx;
int main() {
    Temp arena; const auto root = fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root / "src"); fs::create_directories(root / "tests");
    write(root / "main.cpp", "#include <cx/test/runner_main.hpp>\n#include <iostream>\nint main(int n,char**v){return cx::test::run_main(cx::test::registry(),n,v,std::cout,std::cerr);}\n");
    write(root / "src/component.cpp", "int component_value(){return 7;}\n");
    write(root / "tests/component.cpp", "#include <cx/test/unit.hpp>\nint component_value();\nnamespace{const bool registered=[] {cx::test::registry().add_function(\"component\",\"passes\",[](cx::test::Context& c){c.check(component_value()==7,\"component value\");});return true;}();}\n");
    Json cfg{{"name", "component-fixture"}, {"cpp", 20}, {"safety", {{"mode", "legacy"}}}};
    cfg["native"] = {{"kind", "test"}, {"label", "unit"}, {"sources", Json::array({"main.cpp", "src/component.cpp", "tests/component.cpp"})},
        {"testRunner", {{"kind", "cx-test"}, {"seed", 7}, {"maxInvocations", 16}}},
        {"testComponents", Json::array({{{"name", "component"}, {"sources", Json::array({"src/component.cpp"})}, {"tests", Json::array({"tests/component.cpp"})}}})}};
    const Json toolchain{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.fixture"}, {"sdkVersion", "10.fixture"}, {"tools", {{"cl", "cl.exe"}, {"link", "link.exe"}, {"lib", "lib.exe"}}}, {"environment", Json::object()}};
    Options options; options.command = "test";
    const auto input = msvc::project_input(root, cfg, options, &toolchain, "demo");
    const auto plan = msvc::make_plan(root, input);
    const auto invocations = msvc::cx_test_invocations(plan, options);
    assert(invocations.size() == 1);
    const auto& binding = invocations[0].action.at("metadata").at("componentPlan");
    assert(binding.at("runner").at("binary") == plan.at("target").at("output"));
    assert(binding.at("runner").at("format") == "json" && binding.at("runner").at("seed") == 7);
    assert(binding.at("runner").at("maxInvocations") == 16 && binding.at("sourceBindings").size() == 2);
    assert(binding.at("sourceBindings")[0].at("translationUnit") == u8(root / "src/component.cpp"));
    assert(binding.at("runner").at("args") == invocations[0].action.at("arguments"));
    const auto listing = msvc::cx_test_list(plan, invocations);
    assert(listing.at("cases").at("demo/unit").at("componentPlan").at("components")[0].at("name") == "component");

    test::Registry registry; registry.add_function("component", "passes", [](test::Context& context) { context.check(true, "real runner report"); });
    auto arguments = invocations[0].action.at("arguments").get<Strings>(); arguments.insert(arguments.begin(), "owned-unit-runner");
    std::vector<char*> argv; for (auto& argument : arguments) argv.push_back(argument.data());
    std::ostringstream out, err;
    const auto status = test::run_main(registry, static_cast<int>(argv.size()), argv.data(), out, err);
    msvc::CxTestExecution execution{invocations[0], {status, out.str(), err.str()}};
    const auto report = msvc::cx_test_report({{"success", true}, {"status", 0}, {"target", plan.at("target")}}, {execution});
    assert(report.at("success") == true && report.at("passed") == 1);
    assert(report.at("unitRunners").at("demo/unit").at("componentPlan") == binding);
    auto unknown = plan; unknown["target"]["cxTest"]["native"]["testComponents"][0]["tests"] = Json::array({"tests/not-in-target.cpp"});
    bool rejected = false; try { msvc::cx_test_invocations(unknown, options); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
}
