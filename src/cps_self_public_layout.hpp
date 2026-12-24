// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_install_package_layout.hpp"

#include <map>

namespace cx::cps {

// Build package layout inputs from actual parsed native cx.toml manifests.
// `workspace` is the explicit cx-cps-native-self-public-layout/1 mapping:
//
// Reuses the normal workspace-installation fields (platform, packages and
// public usage mappings), plus the normal nativeLayout, an absolute prefix,
// and optional explicit workspaceRoot for relative public source roots.
//
// Component IDs, dependencies and public usage come from each manifest's
// public_components/export_workspace_installation. No parallel component or
// artifact model is inferred by this adapter.
// The artifact report is passed through to the native layout exporter, which
// requires observed products for all binary and module material.
std::vector<PackageLayoutExport> plan_self_public_layout(
    const std::map<string, Json>& manifests,
    const Json& workspace,
    const Json& artifact_report);

} // namespace cx::cps
