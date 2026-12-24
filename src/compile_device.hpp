// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cx/compile_device_selection.hpp>

namespace cx {
struct CompileDeviceDeclaration { string package, device; };
struct CompileDeviceRequest {
    string requested, family;
    Strings hosted_reasons;
    bool native_facts = false;
};

// Pure configuration selection. No tool discovery, compiler invocation or
// availability claim occurs in these functions.
string requested_compile_device(const string& cli, const std::vector<CompileDeviceDeclaration>&);
string requested_compile_device(const Plan&, const Options&, bool host_only = false);
CompileDeviceRequest compile_device_request(const Plan&, const Options&, const string& family,
                                            bool host_only = false);
CompileDeviceSelection select_compile_device(const CompileDeviceRequest&);
Json compile_device_data(const CompileDeviceSelection&);
Strings compile_device_arguments(const CompileDeviceSelection&);
void configure_compile_device(Compiler&, const CompileDeviceSelection&);
// Host tools omit target runtime flags but still consume their selected device.
void append_compile_device_flags(Strings&, const Compiler&);
} // namespace cx
