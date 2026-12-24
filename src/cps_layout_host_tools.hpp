// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_install_package_layout.hpp"
namespace cx::cps {
// Consume explicit hostTools mappings after the normal target package export.
// Reports are actual completed report objects, not filenames or producers.
Result<PackageLayoutExport> attach_layout_host_tools(const NativePackageLayout&,
    PackageLayoutExport,const std::vector<Json>& completed_reports);
}
