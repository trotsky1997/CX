// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_install_package_layout.hpp"
namespace cx::cps {
struct PackageModuleDelivery {
    std::map<string,Json> configuration_components;
    std::vector<PackageLayoutDocument> metadata;
};
Result<PackageModuleDelivery> package_module_delivery(
    const NativePackageLayout&,const Json& completed_report,InstallManifestOptions&);
}
