// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_install_package_layout.hpp"
#include "cps_runtime_stage.hpp"
#include <set>
namespace cx::cps {
struct ExternalRuntimeInput {
    string node;
    Package package;
    SelectedComponent selected;
};
// Reads explicitly selected local installed packages with their normal local
// supplements. No dependency search, producer execution or ABI inference.
Result<std::vector<ExternalRuntimeInput>> external_runtime_inputs(
    const std::vector<NativePackageLayout>&,const string& source_configuration,const string& target);
Result<RuntimePlan> external_runtime_files(
    const std::vector<ExternalRuntimeInput>&,const std::set<string>& reachable,
    const Resolution&,const RuntimePlanOptions&);
}
