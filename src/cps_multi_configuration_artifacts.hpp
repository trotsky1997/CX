// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_install_package_layout.hpp"

namespace cx::cps {

// The target is the native report's target identity. The configuration is
// the native spelling (dev or release), independent of the CPS spelling.
struct NativeReportSelection {
    string target;
    string configuration;
};
// Accept a single completed report (including its normal command wrapper), or
// an explicit cx-build-artifact-reports/1 {reports:[...]} owning bundle.
std::vector<Json> native_artifact_reports(const Json&);
string native_report_target(const NativePackageLayout&,const std::vector<Json>&);
std::vector<PackageLayoutExport> export_native_report_batch(
    const std::vector<NativePackageLayout>&,const Json&);

// Select and merge completed native reports for one target and configuration.
// Distinct reports may contribute different products. Duplicate node/path
// pairs and conflicting graph identities are rejected. Artifact records are
// retained verbatim, including companion-product metadata.
// Throws std::invalid_argument on missing or invalid input.
Json select_native_artifacts(const std::vector<Json>& reports,
                             const NativeReportSelection& selection);

// Export one package using its explicit native target and per-configuration
// install bindings. Each configuration is exported from its own selected
// native report. The returned documents and manifest own their data.
// Configuration names in layout.configurations are public CPS names.
PackageLayoutExport export_multi_configuration_artifacts(
    const NativePackageLayout& layout, const string& target,
    const std::vector<Json>& reports);

} // namespace cx::cps
