// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// A profile replaces the *entire* ordered set. Keep both sets in the plan so
// switching profiles never rewrites a package lock or changes its identity.
inline const Json &native_sources(const Json &native, bool release) {
    return native.at(release && native.contains("sourcesRelease") ? "sourcesRelease" : "sources");
}
inline const Json *native_generators(const Json &native, bool release) {
    const char *profile = release ? "generatorsRelease" : "generatorsDev";
    if (native.contains(profile)) return &native.at(profile);
    return native.contains("generators") ? &native.at("generators") : nullptr;
}
inline Strings native_generated_outputs(const Json &native, bool release) {
    Strings result;
    if (const auto *specification = native_generators(native, release)) {
        for (const auto &action : specification->at("actions"))
            for (const auto &output : action.at("outputs")) result.push_back(output.get<string>());
    }
    return result;
}
} // namespace cx
