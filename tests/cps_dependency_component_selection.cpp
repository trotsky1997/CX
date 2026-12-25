// SPDX-License-Identifier: Apache-2.0
#include "cps_dependency_component_selection.hpp"

#include <cassert>

using namespace cx::cps;
using cx::Json;

// The parent test runner may call this function.
void test_cps_dependency_component_selection() {
    const Json target = {
        {"architecture", "x86_64"}, {"abi", "gnu"},
        {"configuration", "Release"}, {"role", "shared"}, {"toolset", "gcc"}
    };
    Json matching = {
        {"type", "dylib"}, {"location", "@prefix@/lib/libgood.so"},
        {"x_cx_native_abi", target}
    };
    Json different = matching;
    different["x_cx_native_abi"]["architecture"] = "aarch64";
    Json missing = matching;
    missing.erase("x_cx_native_abi");

    Package package;
    package.name = "Sample";
    package.prefix = "/sample";
    package.components = Json::object();
    package.components["bad"] = different;
    package.components["uncertain"] = missing;
    package.components["good"] = matching;
    package.components["also_good"] = matching;

    std::vector<DependencyComponentCandidate> candidates = {
        {"Sample", "bad", "", "Sample:bad"},
        {"Sample", "uncertain", "", "Sample:uncertain"},
        {"Sample", "good", "", "Sample:good"},
        {"Sample", "also_good", "", "Sample:also_good"}
    };
    auto result = select_dependency_component({package}, candidates, target);
    assert(result.candidates.size() == candidates.size());
    assert(result.candidates[0].abi.status == NativeAbiStatus::incompatible);
    assert(result.candidates[1].abi.status == NativeAbiStatus::unknown);
    assert(result.status == NativeAbiStatus::compatible);
    assert(result.index && *result.index == 2);
    assert(result.candidates[2].resolution.has_value());

    auto uncertain = select_dependency_component({package},
        {candidates[0], candidates[1]}, target);
    assert(uncertain.status == NativeAbiStatus::unknown && !uncertain.index);
    auto incompatible = select_dependency_component({package}, {candidates[0]}, target);
    assert(incompatible.status == NativeAbiStatus::incompatible && !incompatible.index);
    auto empty = select_dependency_component({package}, {}, target);
    assert(empty.status == NativeAbiStatus::unknown && !empty.index);

    auto unavailable = select_dependency_component({}, {candidates[2]}, target);
    assert(unavailable.status == NativeAbiStatus::unknown && !unavailable.index);
    auto ambiguous = select_dependency_component({package, package}, {candidates[2]}, target);
    assert(ambiguous.status == NativeAbiStatus::unknown && !ambiguous.index);

    auto other = package;
    other.name = "Other";
    package.default_components = {"good"};
    package.configurations = {"Release", "Debug"};
    const std::vector<DependencyComponentCandidate> aliases{
        {"Sample", "good", "Release", "Other:good@Release"},
        {"Sample", "good", "Release", "Sample:bad@Release"},
        {"Sample", "good", "Release", "Sample"},
        {"Sample", "good", "Release", "Sample:good@Debug"},
        {"Sample", "good", "Release", "Sample:good@"},
        {"Sample", "good", "Release", "Sample:good@Release"}
    };
    auto identities = select_dependency_component({package, other}, aliases, target);
    assert(identities.status == NativeAbiStatus::compatible && identities.index == 5);
    for (std::size_t index = 0; index < 5; ++index) {
        assert(identities.candidates[index].abi.status == NativeAbiStatus::unknown);
        assert(!identities.candidates[index].resolution);
    }
    assert(identities.candidates[4].resolution_error.has_value());
    assert(identities.candidates[5].resolution->selected.front().at("configuration") == "Release");

    auto broken = package;
    broken.components["good"]["requires"] = Json::array({"Absent:missing"});
    auto unresolved = select_dependency_component({broken}, {candidates[2]}, target);
    assert(unresolved.status == NativeAbiStatus::unknown && !unresolved.index);
    assert(unresolved.candidates[0].resolution_error.has_value());
}
