// SPDX-License-Identifier: Apache-2.0
#include "msvc_debug_launch_inputs.hpp"
#include "backend_extensions.hpp"
namespace cx::msvc {
Json debug_launch_inputs(const Json& toolchain, const Json& target, const Strings& arguments) {
    const auto application = run_action(toolchain, target, arguments);
    Json result{{"format", "cx-msvc-debug-launch-inputs/1"}, {"request", "launch"},
        {"scope", "owned-local-child"}, {"program", application.at("program")}, {"cwd", application.at("directory")},
        {"arguments", application.at("arguments")}, {"environment", application.at("environment")},
        {"target", toolchain.at("target")}, {"stopOnEntry", true}, {"attachSupported", false}, {"launched", false}};
    if (target.contains("pdb")) {
        if (!target.at("pdb").is_string() || target.at("pdb").get_ref<const string&>().empty()) fail("msvc_debug", "pdb must be an explicit local file path");
        const auto declared = path(target.at("pdb").get<string>());
        result["pdb"] = u8((declared.is_absolute() ? declared : path(application.at("directory").get<string>()) / declared).lexically_normal());
        result["symbols"] = {{"status", "explicit-local-declaration"}, {"loaded", false}};
    }
    if (application.value("metadata", Json::object()).contains("runtimeStaging"))
        result["runtimeStaging"] = application.at("metadata").at("runtimeStaging");
    return result;
}
debug::LaunchOptions debug_launch_options(const Json& input) {
    if (input.value("format", string{}) != "cx-msvc-debug-launch-inputs/1" || input.value("request", string{}) != "launch" ||
        input.value("scope", string{}) != "owned-local-child") fail("msvc_debug", "debug launch requires this MSVC owned-child input model");
    debug::LaunchOptions result;
    result.program = path(input.at("program").get<string>()); result.directory = path(input.at("cwd").get<string>());
    result.arguments = input.at("arguments").get<Strings>(); result.stop_on_entry = input.value("stopOnEntry", true);
    if (!input.at("environment").is_object()) fail("msvc_debug", "debug environment must be an object");
    for (const auto& [name, value] : input.at("environment").items()) {
        if (!value.is_string()) fail("msvc_debug", "debug environment values must be strings");
        result.environment.emplace_back(name, value.get<string>());
    }
    return result;
}
}
