// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_native_resource_delivery.hpp"

#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace cx::cps {

// Package and component names identify an owner within the report.
using NativeResourceOwner = std::pair<string, string>;

// Indices refer to the owning report's component deliveries and their copies.
struct NativeResourceLocation {
    NativeResourceOwner owner;
    std::size_t delivery_index;
    std::size_t copy_index;
};

struct NativeResourceCollision {
    string package;
    Path destination;
    std::vector<NativeResourceLocation> locations;
};

struct NativeResourceReport {
    // Retains each binding, delivery state, diagnostic and copy verbatim.
    std::map<NativeResourceOwner, std::vector<PackageResourceDelivery>> components;
    std::vector<NativeResourceCollision> collisions;
};

// Own a snapshot of the selected deliveries. Destinations are compared
// lexically within each package, across all targets and configurations.
// Every copy is retained, including copies with colliding destinations.
// No filesystem access is performed.
NativeResourceReport native_resource_report(
    const std::vector<PackageResourceDelivery>& deliveries);

} // namespace cx::cps
