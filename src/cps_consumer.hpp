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
// Current independently Native installed-CPS boundary. These return
// only selected actual managed material; no transferable Strict safety.
Json native_cps_installed_material(const cps::Package&,const cps::Resolution&,const Strings& requested);
void native_cps_require_current(const Node&);
Strings native_cps_archive_inputs(const Plan&);
void native_cps_compile_arguments(Strings&,const Plan&,const Node&,bool tests);
void native_cps_validate_tu_inputs(const Plan&,const Node&,const Json& dependency_facts,bool tests);
Json native_cps_materials(const Plan&);

void stage_cps_runtime(const Plan&, const Node&, const Path& executable, bool tests = false);
}

