// SPDX-License-Identifier: Apache-2.0
#include "../src/compile_device.hpp"
#include "../src/interpreter_run.hpp"
#include "../src/msvc_backend.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> string blocked(Action action) {
    try { action(); }
    catch (const internal::Failure& error) {
        require(error.code == "compile_device" || error.code == "interpreter", "unexpected failure category");
        return error.what();
    }
    throw std::runtime_error("expected a device policy failure");
}
Json configuration(string device = {}, string family = "cxc") {
    Json cfg{{"cpp", 23}, {"toolchain", {{"compiler", family}}}, {"requires", Json::object()},
             {"safety", {{"mode", "legacy"}}}, {"generate", Json::object()}};
    if (!device.empty()) cfg["toolchain"]["compileDevice"] = device;
    return cfg;
}
Plan local_plan(const Json& cfg) {
    Plan plan; plan.target = host(); plan.roots = {"app"}; plan.order = {"app"};
    plan.nodes.emplace("app", Node{"app", "app", {}, false, cfg, {}, {}});
    return plan;
}
void selection_and_driver_arguments() {
    const auto historical = select_compile_device({{}, "cxc", {}});
    require(!historical.configured() && compile_device_arguments(historical).empty() && compile_device_data(historical).empty(),
        "an unset device leaves historical driver arguments and reporting unchanged");
    const auto cpu = select_compile_device({"cpu", "cxc", {"semantic safety requires hosted"}});
    require(cpu.device == "cpu" && cpu.backend.empty() && compile_device_arguments(cpu) == Strings{"--compile-device=cpu"},
        "explicit CPU preserves the current CXC backend");
    const auto gpu = select_compile_device({"gpu", "cxc", {}});
    require(gpu.device == "gpu" && gpu.backend == "native" &&
        compile_device_arguments(gpu) == Strings({"--backend=native", "--compile-device=gpu"}),
        "GPU enters the real native CXC driver route");
    const auto automatic = select_compile_device({"auto", "cxc", {}});
    require(automatic.device == "auto" && automatic.backend == "native", "unconstrained CXC auto uses actual driver device selection");
    const auto hosted = select_compile_device({"auto", "cxc", {"app requires hosted reflection", "runtime static requires hosted"}});
    require(hosted.device == "cpu" && hosted.backend == "gcc" && hosted.requested == "auto" &&
        hosted.reason.find("reflection") != string::npos && hosted.reason.find("runtime") != string::npos,
        "auto reports the concrete hosted CPU constraints");
    const auto data = compile_device_data(hosted);
    require(data.at("requested") == "auto" && data.at("selected") == "cpu" && data.at("backend") == "gcc" &&
        data.at("availability") == "reported-by-selected-driver", "report distinguishes request, selection and unprobed availability");
    require(blocked([&] { select_compile_device({"gpu", "cxc", {"app requires hosted reflection"}}); }).find("reflection") != string::npos,
        "explicit GPU has a concrete incompatible-feature error");
    for (const auto* family : {"gcc", "clang", "msvc"}) {
        for (const auto* mode : {"cpu", "auto"}) {
            const auto selection = select_compile_device({mode, family, {}});
            require(selection.device == "cpu" && selection.backend.empty() && compile_device_arguments(selection).empty(),
                "external compiler CPU paths never receive CXC-only flags");
        }
        require(blocked([&] { select_compile_device({"gpu", family, {}}); }).find("CXC native") != string::npos,
            "external compiler explicit GPU cannot silently use CPU");
    }
}
void request_precedence_and_same_compiler_conflicts() {
    std::vector<CompileDeviceDeclaration> declarations{{"app", "gpu"}, {"dependency", "cpu"}};
    const auto error = blocked([&] { requested_compile_device({}, declarations); });
    require(error.find("app") != string::npos && error.find("dependency") != string::npos,
        "same-compiler declaration conflict identifies both owners");
    require(requested_compile_device("auto", declarations) == "auto", "explicit CLI overrides conflicting manifest device preferences");
    require(requested_compile_device({}, {{"app", "cpu"}, {"dependency", "cpu"}}) == "cpu", "matching declarations retain their selected device");
    blocked([&] { requested_compile_device("cuda", {}); });
    Options options; options.command = "build";
    auto plan = local_plan(configuration("gpu"));
    require(choose_compiler(plan, options) == "cxc", "an explicit GPU plan selects CXC without constructing or querying a compiler");
    plan.nodes.at("app").cfg["toolchain"].erase("compiler");
    require(choose_compiler(plan, options) == "cxc", "GPU supplies CXC when no compiler was declared");
    plan.nodes.emplace("dependency", Node{"dependency", "dependency", {}, false, configuration("cpu"), {}, {}});
    blocked([&] { choose_compiler(plan, options); });
    options.compile_device = "cpu";
    require(requested_compile_device(plan, options) == "cpu", "normal Plan selection uses CLI precedence");
}
void actual_project_constraints_and_host_roles() {
    Options options; options.command = "check";
    auto plan = local_plan(configuration("auto"));
    plan.nodes.at("app").cfg["safety"]["mode"] = "strict";
    auto selection = select_compile_device(compile_device_request(plan, options, "cxc"));
    require(selection.device == "cpu" && selection.backend == "gcc" && selection.reason.find("semantic safety") != string::npos,
        "actual existing semantic safety policy constrains auto");
    plan.nodes.at("app").cfg = configuration("auto");
    plan.nodes.at("app").cfg["requires"]["reflection"] = true;
    selection = select_compile_device(compile_device_request(plan, options, "cxc"));
    require(selection.device == "cpu" && selection.reason.find("app") != string::npos && selection.reason.find("reflection") != string::npos,
        "resolved requires fields produce an owner-specific hosted reason");
    plan.nodes.at("app").cfg = configuration("auto");
    plan.nodes.at("app").cfg["toolchain"]["runtime"] = "freestanding";
    selection = select_compile_device(compile_device_request(plan, options, "cxc"));
    require(selection.device == "cpu" && selection.reason.find("freestanding") != string::npos, "non-auto runtime follows actual hosted driver contract");
    plan.nodes.at("app").cfg = configuration("auto");
    plan.target = machine(host().id == "linux-arm64" ? "linux-x64" : "linux-arm64");
    plan.nodes.emplace("tool", Node{"tool", "tool", {}, true, configuration("gpu"), {}, {}});
    require(requested_compile_device(plan, options) == "auto" && requested_compile_device(plan, options, true) == "gpu",
        "cross-target and host-tool compilers have distinct manifest device scopes");
    selection = select_compile_device(compile_device_request(plan, options, "cxc"));
    require(selection.device == "cpu" && selection.reason.find("cross compiler") != string::npos,
        "cross-target auto follows the actual installed CPU compiler route");
    selection = select_compile_device(compile_device_request(plan, options, "cxc", true));
    require(selection.device == "gpu" && selection.backend == "native", "a separate unconstrained host CXC can select native GPU");
}
void native_compile_facts_selection() {
    Options options;
    options.command = "check";
    options.compile_facts = true;
    auto plan = local_plan(configuration());
    auto request = compile_device_request(plan, options, "cxc");
    auto selected = select_compile_device(request);
    require(selected.requested == "cpu" && selected.backend == "native",
        "compile facts explicitly select the native CPU analysis path by default");
    options.compile_device = "auto";
    selected = select_compile_device(compile_device_request(plan,options,"cxc"));
    require(selected.device == "auto" && selected.backend == "native",
        "compile facts retain native automatic execution device selection");
    auto args = forward(options,"check");
    require(std::find(args.begin(),args.end(),"--compile-facts") != args.end(),
        "normal lint/check forwarding preserves compile facts");
    require(blocked([&] { select_compile_device(compile_device_request(plan,options,"msvc")); }).find("native CXC") != string::npos,
        "external compiler reports unsupported native facts");
    plan.nodes.at("app").cfg["safety"]["mode"] = "strict";
    require(blocked([&] { select_compile_device(compile_device_request(plan,options,"cxc")); }).find("semantic safety") != string::npos,
        "hosted strict does not implicitly select a different compiler frontend");
}
void actual_forward_and_boundary_entries() {
    Options options; options.compile_device = "auto";
    for (const auto* command : {"build", "check", "run", "lock", "fetch", "plan"}) {
        const auto arguments = forward(options, command);
        const auto at = std::find(arguments.begin(), arguments.end(), "--compile-device");
        require(at != arguments.end() && at + 1 != arguments.end() && *(at + 1) == "auto", "child commands retain the user's explicit device request");
    }
    require(forward(options, "fmt") == Strings{"fmt"}, "formatting keeps its existing source-only forwarding contract");
    auto msvc_cfg = configuration("gpu", "msvc"); msvc_cfg["native"] = {{"kind", "app"}, {"sources", {"main.cpp"}}};
    require(blocked([&] { msvc::project_input({}, msvc_cfg, Options{}); }).find("CXC native") != string::npos,
        "real MSVC project entry rejects GPU before discovery or source actions");
    options.command = "run"; options.execution_mode = "interpret";
    blocked([&] { interpreter_run_request(options, Json::object(), path("main.cpp"), {}, {}); });
    options.compile_device = "cpu";
    auto request = interpreter_run_request(options, Json::object(), path("main.cpp"), {}, {});
    const auto invocation = interpreter_run_command(options, request, path("cxc"));
    require(std::find(invocation.arguments.begin(), invocation.arguments.end(), "--compile-device=cpu") != invocation.arguments.end(),
        "interpreted CPU lowering consumes the explicit device rather than ignoring it");
}
}
int main() {
    try {
        selection_and_driver_arguments(); request_precedence_and_same_compiler_conflicts();
        actual_project_constraints_and_host_roles(); native_compile_facts_selection(); actual_forward_and_boundary_entries();
        std::cout << "compile device policy units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
