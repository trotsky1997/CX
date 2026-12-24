// SPDX-License-Identifier: Apache-2.0
#include "compile_device.hpp"
#include "cross.hpp"
#include "safety.hpp"
#include <algorithm>

namespace cx {
namespace {
void device_error(const string& message, Json evidence = Json::object()) {
    internal::Failure error("compile_device", message);
    error.evidence = std::move(evidence);
    throw error;
}
void require_device(const string& value, const string& origin) {
    if (value != "cpu" && value != "gpu" && value != "auto")
        device_error(origin + " requires cpu, gpu or auto", {{"field", origin}, {"value", value}});
}
bool applicable(const Plan& plan, const Node& node, bool host_only) {
    return host_only ? node.is_host : !node.is_host || plan.target.id == host().id;
}
string manifest_device(const Json& cfg, const string& owner) {
    const auto toolchain = cfg.value("toolchain", Json::object());
    if (!toolchain.is_object()) device_error(owner + ".toolchain must be an object");
    const char* field = toolchain.contains("compileDevice") ? "compileDevice" : "compile-device";
    if (!toolchain.contains(field)) return {};
    if (!toolchain.at(field).is_string()) device_error(owner + ".toolchain.compile-device must be a string");
    return toolchain.at(field).get<string>();
}
void reason(Strings& reasons, string value) {
    if (std::find(reasons.begin(), reasons.end(), value) == reasons.end()) reasons.push_back(std::move(value));
}
}
string requested_compile_device(const string& cli, const std::vector<CompileDeviceDeclaration>& declarations) {
    if (!cli.empty()) { require_device(cli, "--compile-device"); return cli; }
    string selected, owner;
    for (const auto& item : declarations) {
        if (item.device.empty()) continue;
        require_device(item.device, item.package + ".toolchain.compile-device");
        if (!selected.empty() && selected != item.device)
            device_error("conflicting compile-device declarations: " + owner + " requires " + selected +
                         "; " + item.package + " requires " + item.device + ". Select --compile-device explicitly.",
                         {{"firstPackage", owner}, {"firstDevice", selected}, {"package", item.package}, {"device", item.device}});
        selected = item.device; owner = item.package;
    }
    return selected;
}
string requested_compile_device(const Plan& plan, const Options& options, bool host_only) {
    std::vector<CompileDeviceDeclaration> declarations;
    for (const auto& [id, node] : plan.nodes)
        if (applicable(plan, node, host_only)) declarations.push_back({id, manifest_device(node.cfg, id)});
    return requested_compile_device(options.compile_device, declarations);
}
CompileDeviceRequest compile_device_request(const Plan& plan, const Options& options,
                                            const string& family, bool host_only) {
    CompileDeviceRequest request{requested_compile_device(plan, options, host_only), family, {}};
    request.native_facts = options.compile_facts && !host_only;
    if (request.native_facts && request.requested.empty()) request.requested = "cpu";
    if (request.requested.empty()) return request;
    Plan scope = plan;
    std::erase_if(scope.nodes, [&](const auto& item) { return !applicable(plan, item.second, host_only); });
    if (semantic_safety(scope, options)) reason(request.hosted_reasons, "CXC Strict/verified semantic safety requires the hosted C++ frontend");
    if (!host_only && plan.target.id != host().id)
        reason(request.hosted_reasons, "target " + plan.target.id + " uses the installed cross compiler on the CPU");
    if (!options.runtime.empty() && options.runtime != "auto")
        reason(request.hosted_reasons, "--runtime=" + options.runtime + " requires the hosted CXC backend");
    if (options.asan || options.ubsan || options.tsan || options.command == "coverage" || options.command == "profile" || options.command == "fuzz")
        reason(request.hosted_reasons, "selected instrumentation requires the existing hosted compiler/runtime path");
    if (options.cuda) reason(request.hosted_reasons, "CUDA compilation uses the existing NVCC/hosted compiler path");
    for (const auto& [id, node] : scope.nodes) {
        const auto toolchain = node.cfg.value("toolchain", Json::object());
        const auto runtime = toolchain.value("runtime", string("auto"));
        if (runtime != "auto") reason(request.hosted_reasons, id + ".toolchain.runtime=" + runtime + " requires the hosted CXC backend");
        const auto required = node.cfg.value("requires", Json::object());
        if (required.value("reflection", false)) reason(request.hosted_reasons, id + " requires hosted reflection support");
        if (required.value("contracts", false)) reason(request.hosted_reasons, id + " requires hosted contracts support");
        if (!required.value("proposals", Json::array()).empty()) reason(request.hosted_reasons, id + " requires hosted experimental proposal support");
        if (node.cfg.contains("cuda")) reason(request.hosted_reasons, id + " uses the existing NVCC/hosted compiler path");
    }
    return request;
}
CompileDeviceSelection select_compile_device(const CompileDeviceRequest& request) {
    CompileDeviceSelection result{request.requested, request.family, {}, {}, {}};
    if (request.requested.empty()) return result;
    require_device(request.requested, "compile-device");
    if (request.native_facts) {
        if (!request.family.empty() && request.family != "cxc")
            device_error("compile facts require the native CXC frontend", {{"compiler", request.family}});
        if (!request.hosted_reasons.empty())
            device_error("compile facts cannot use native CXC for this configuration: " +
                join(request.hosted_reasons, "; "), {{"reasons", request.hosted_reasons}});
        result.device = request.requested;
        result.backend = "native";
        result.reason = "native CXC explicitly selected for LowIR compile facts";
        return result;
    }
    if (request.family != "cxc") {
        if (request.requested == "gpu")
            device_error("GPU compile execution requires the CXC native backend; selected compiler is " +
                         (request.family.empty() ? string("unresolved") : request.family),
                         {{"requested", "gpu"}, {"compiler", request.family}});
        if (request.family.empty()) {
            result.device = request.requested;
            result.reason = "compiler selection is pending; no compiler was queried";
        } else {
            result.device = "cpu";
            result.reason = request.family + " compilation uses its existing CPU backend; no CXC device flags are passed";
        }
        return result;
    }
    if (request.requested == "cpu") {
        result.device = "cpu";
        result.reason = "CPU requested; the existing CXC backend selection is retained";
        return result;
    }
    if (!request.hosted_reasons.empty()) {
        const auto why = join(request.hosted_reasons, "; ");
        if (request.requested == "gpu")
            device_error("explicit GPU compile execution is unavailable: " + why,
                         {{"requested", "gpu"}, {"compiler", "cxc"}, {"reasons", request.hosted_reasons}});
        result.device = "cpu"; result.backend = "gcc";
        result.reason = "auto selected hosted CPU: " + why;
        return result;
    }
    result.device = request.requested; result.backend = "native";
    result.reason = request.requested == "gpu"
        ? "explicit GPU request uses CXC native byte classification; the driver reports actual device availability"
        : "auto uses CXC native device selection; the driver reports device availability and any CPU fallback";
    return result;
}
Json compile_device_data(const CompileDeviceSelection& selection) {
    if (!selection.configured()) return Json::object();
    return {{"requested", selection.requested}, {"selected", selection.device},
            {"compiler", selection.family.empty() ? string("auto") : selection.family},
            {"backend", selection.backend.empty() ? Json(nullptr) : Json(selection.backend)},
            {"reason", selection.reason}, {"availability", "reported-by-selected-driver"}};
}
void configure_compile_device(Compiler& compiler, const CompileDeviceSelection& selection) {
    compiler.compile_device_requested = selection.requested;
    compiler.compile_device = selection.device;
    compiler.compile_device_backend = selection.backend;
    compiler.compile_device_reason = selection.reason;
}
void append_compile_device_flags(Strings& arguments, const Compiler& compiler) {
    auto flags = compile_device_arguments({compiler.compile_device_requested, compiler.family,
        compiler.compile_device, compiler.compile_device_backend, compiler.compile_device_reason});
    arguments.insert(arguments.end(), flags.begin(), flags.end());
}
Strings compile_device_arguments(const CompileDeviceSelection& selection) {
    Strings arguments;
    if (selection.family != "cxc" || selection.device.empty()) return arguments;
    if (!selection.backend.empty()) arguments.push_back("--backend=" + selection.backend);
    arguments.push_back("--compile-device=" + selection.device);
    return arguments;
}
} // namespace cx
