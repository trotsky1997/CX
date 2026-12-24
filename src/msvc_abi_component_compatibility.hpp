// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_native_abi_selection.hpp"
#include <string>
#include <vector>

namespace cx::msvc {

// Translate an abi_profile result into the native CPS target tuple.
// Configuration and role describe the intended link operation. For clang-cl
// and cxc-msvc, declared_abi must explicitly identify the C++ ABI. A family
// label alone does not establish that ABI. Empty values remain unknown.
Json native_abi_target(const Json& profile, const std::string& configuration,
                       const std::string& role,
                       const std::string& declared_abi = {});

// Components are explicit CPS component records, in caller preference order.
// Their x_cx_native_abi metadata is interpreted by the CPS implementation.
cps::NativeAbiResult native_abi_compatibility(
    const Json& component, const Json& profile,
    const std::string& configuration, const std::string& role,
    const std::string& declared_abi = {});

cps::NativeAbiSelection select_native_abi(
    const std::vector<Json>& components, const Json& profile,
    const std::string& configuration, const std::string& role,
    const std::string& declared_abi = {});

// Structured component-selection evidence for the MSVC ABI command.
Json native_abi_component_report(const std::vector<Json>& components, const Json& profile,
                                 const std::string& configuration, const std::string& role,
                                 const std::string& declared_abi = {});

} // namespace cx::msvc
