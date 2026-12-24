// SPDX-License-Identifier: Apache-2.0
#include "msvc_abi_component_compatibility.hpp"

namespace cx::msvc {
namespace {

std::string string_field(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto it = value.find(key);
    if (it == value.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

bool valid_runtime(const std::string& runtime) {
    return runtime == "MD" || runtime == "MDd" ||
           runtime == "MT" || runtime == "MTd";
}

} // namespace

Json native_abi_target(const Json& profile, const std::string& configuration,
                       const std::string& role, const std::string& declared_abi) {
    Json target = Json::object();
    target["configuration"] = configuration;
    target["role"] = role;
    if (string_field(profile, "format") != "cx-msvc-abi/1" ||
        !profile.is_object() || !profile.contains("abi")) return target;

    const Json& tuple = profile.at("abi");
    const auto architecture = string_field(tuple, "target");
    if (architecture == "x64" || architecture == "x86" || architecture == "arm64")
        target["architecture"] = architecture;

    const auto family = string_field(tuple, "family");
    const auto toolset = string_field(tuple, "toolsetVersion");
    const auto runtime = string_field(tuple, "runtime");
    if (family == "msvc" || family == "clang-cl" || family == "cxc-msvc") {
        target["family"] = family;
        if (!toolset.empty()) target["toolset"] = toolset;
        if (family == "msvc") {
            // A conflicting explicit declaration cannot establish an ABI.
            if (declared_abi.empty() || declared_abi == "msvc" || declared_abi == "msvc++")
                target["abi"] = "msvc";
        } else if (!declared_abi.empty()) {
            target["abi"] = declared_abi;
        }
    }

    if (valid_runtime(runtime)) {
        const bool debug = runtime == "MDd" || runtime == "MTd";
        const auto it = tuple.find("debug");
        // Reject contradictory or malformed debug declarations by leaving CRT
        // unknown. Configuration remains independent of the CRT suffix.
        if (it == tuple.end() || (it->is_boolean() && it->get<bool>() == debug))
            target["crt"] = runtime;
    }
    return target;
}

cps::NativeAbiResult native_abi_compatibility(
    const Json& component, const Json& profile,
    const std::string& configuration, const std::string& role,
    const std::string& declared_abi) {
    return cps::native_abi_compatibility(
        component, native_abi_target(profile, configuration, role, declared_abi));
}

cps::NativeAbiSelection select_native_abi(
    const std::vector<Json>& components, const Json& profile,
    const std::string& configuration, const std::string& role,
    const std::string& declared_abi) {
    return cps::select_native_abi(
        components, native_abi_target(profile, configuration, role, declared_abi));
}

Json native_abi_component_report(const std::vector<Json>& components, const Json& profile,
                                 const std::string& configuration, const std::string& role,
                                 const std::string& declared_abi) {
    const auto selection=select_native_abi(components,profile,configuration,role,declared_abi);
    const auto label=[](cps::NativeAbiStatus status) {
        switch(status) {
        case cps::NativeAbiStatus::compatible: return "compatible";
        case cps::NativeAbiStatus::incompatible: return "incompatible";
        default: return "unknown";
        }
    };
    Json candidates=Json::array();
    for(std::size_t i=0;i<selection.candidates.size();++i)
        candidates.push_back({{"index",i},{"status",label(selection.candidates[i].status)},
            {"reasons",selection.candidates[i].reasons}});
    Json report={{"format","cx-msvc-cps-selection/1"},{"status",label(selection.status)},
        {"target",native_abi_target(profile,configuration,role,declared_abi)},
        {"candidates",std::move(candidates)}};
    report["selectedIndex"]=selection.index?Json(*selection.index):Json(nullptr);
    return report;
}

} // namespace cx::msvc
