// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
Json package_interface(const Path &root, const Machine &target, Json &binding, const Json &adapter);
bool upstream_threads(const Plan &, const Node &, bool tests = false);
} // namespace cx
