// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_consumer.hpp"

namespace cx {
// Enforce an explicitly exported native MSVC library identity when present.
// Public CPS configuration labels may differ from the recorded source label.
void cps_msvc_native_identity(const Plan&,const Node&,const Json& expected,bool tests=false);
// The normal MSVC project supplies its actual module ABI and selected toolchain.
// Reads explicit installed metadata; never generates or executes a BMI producer.
Json cps_msvc_module_materials(const Plan&, const Node&, const Json& toolchain,
                               const Json& module_abi, bool tests = false);
} // namespace cx
