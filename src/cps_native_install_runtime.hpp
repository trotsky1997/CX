// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_install_delivery.hpp"
#include "cps_native_component_runtime.hpp"
namespace cx::cps {
struct InstalledRuntimeStage {
    string node,configuration,source_configuration;
    RuntimePlan plan;
    string package,component;
    Path prefix;
    string target;
};
// Consume existing native graph relationships and the normal CPS resolver.
// All sources are explicitly bound observed products. No files are accessed.
Result<std::vector<InstalledRuntimeStage>> native_install_runtime_plans(
    const std::vector<NativePackageLayout>&,const std::vector<PackageLayoutExport>&,
    const Json& artifact_report);
// Complete normal product/document installation, followed by requested runtime
// copies through stage_runtime. Preserves actual partial reports on failure.
Result<Json> install_observed_native_packages(const std::vector<NativePackageLayout>&,
                                              const Json& artifact_report,bool replace=false);
}
