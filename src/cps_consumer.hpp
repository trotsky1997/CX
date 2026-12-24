// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
#include "cps_project.hpp"

namespace cx {
bool installed_cps(const Node&);
Node cps_dependency_node(const string& id, const Json& request, const Path& declaring_directory,
                         const Machine&, const Json& consumer, const Options&, const Json& retained = nullptr);
Json cps_backend_arguments(const Plan&, const Node&, const string& backend, bool tests = false,
                           bool installed_module_adapter = false);
void cps_compile_arguments(Strings&, const Plan&, const Node&, const string& backend, bool tests = false);
bool cps_link_arguments(Strings&, const Plan&, const Node&, const string& backend, bool tests = false);
void stage_cps_runtime(const Plan&, const Node&, const Path& executable, bool tests = false);
}

