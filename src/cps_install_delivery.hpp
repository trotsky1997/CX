// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_install_package_layout.hpp"
namespace cx::cps {
// Parse only explicit mappings; no source/artifact discovery or execution.
Result<std::vector<NativePackageLayout>> native_package_layout_input(
    const Json& mapping,const Path& explicit_prefix,const Path& source_base={});
// Copies observed artifacts and writes the declared CPS documents and owning
// installation manifests. Prepares the complete batch before writes. Returns
// an owning partial report if delivery fails; never claims a build took place.
Result<Json> install_native_package_layouts(const std::vector<PackageLayoutExport>&,
                                            bool replace=false);
// Update only the manifest just created by this installation after actual
// runtime delivery. Keeps copied runtime files and borrowed references distinct.
Result<void> update_native_install_manifest(const PackageLayoutExport&,const Json&);
}
