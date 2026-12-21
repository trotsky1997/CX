// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// A profile replaces the *entire* ordered set. Keep both sets in the plan so
// switching profiles never rewrites a package lock or changes its identity.
inline const Json &native_sources(const Json &native, bool release) {
    return native.at(release && native.contains("sourcesRelease") ? "sourcesRelease" : "sources");
}
} // namespace cx
