// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_install_package_layout.hpp"

namespace cx::cps {

enum class ResourceDeliveryState { complete, unavailable, failed };

struct PackageResourceCopy {
    Path source; // The staged file, ready for delivery.
    Path destination; // Relative to the package prefix.
    Path original_source;
};

struct PackageResourceDelivery {
    PackageResourceBinding binding;
    ResourceDeliveryState state = ResourceDeliveryState::unavailable;
    std::vector<PackageResourceCopy> copies;
    string diagnostic;
};

// Consume completed native artifact reports. This operation only manipulates
// values and lexical paths. It never inspects or modifies the filesystem.
// Invalid bindings and conflicting destinations throw std::invalid_argument.
std::vector<PackageResourceDelivery> native_resource_deliveries(
    const std::vector<PackageResourceBinding>& bindings, const Json& artifact_report);

// Append completed resource copies to the installation manifest options.
// Unavailable and failed deliveries are rejected to avoid incomplete installs.
void append_native_resource_artifacts(InstallManifestOptions& options,
    const std::vector<PackageResourceDelivery>& deliveries);

} // namespace cx::cps
