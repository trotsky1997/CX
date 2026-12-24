// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx::cps {
// Explicit installed-package description. The pure overload receives parsed
// manifests keyed by their real package names. The path overload reads only the
// manifest paths selected in the mapping. Neither installs nor reads artifacts.
Result<Json> export_workspace_installation(const Json& manifests,const Json& mapping);
Result<Json> export_workspace_installation(const Path& workspace_root,const Json& mapping);
// Attach observed normal native/MSVC products to the existing owning workspace
// usage export. mapping.nativeLayout uses cx-cps-native-package-layout/1;
// descriptions are taken from the normal workspace export. No files are copied.
Result<Json> observe_workspace_installation(const Json& workspace_export,const Json& mapping,
                                            const Json& artifact_report,const Path& prefix);
} // namespace cx::cps
