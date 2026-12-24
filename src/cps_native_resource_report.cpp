// SPDX-License-Identifier: Apache-2.0
#include "cps_native_resource_report.hpp"

namespace cx::cps {

NativeResourceReport native_resource_report(
    const std::vector<PackageResourceDelivery>& deliveries) {
    NativeResourceReport report;
    using DestinationKey = std::pair<string, Path>;
    std::map<DestinationKey, std::vector<NativeResourceLocation>> destinations;

    for (const auto& delivery : deliveries) {
        NativeResourceOwner owner{delivery.binding.package, delivery.binding.component};
        auto& component = report.components[owner];
        const auto delivery_index = component.size();
        component.push_back(delivery);

        for (std::size_t i = 0; i < delivery.copies.size(); ++i) {
            const auto& copy = delivery.copies[i];
            auto destination = copy.destination.lexically_normal();
            destinations[{owner.first, destination}].push_back({owner, delivery_index, i});
        }
    }

    for (const auto& entry : destinations) {
        if (entry.second.size() > 1) {
            report.collisions.push_back({entry.first.first, entry.first.second, entry.second});
        }
    }
    return report;
}

} // namespace cx::cps
