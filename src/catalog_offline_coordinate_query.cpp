// SPDX-License-Identifier: Apache-2.0
#include "catalog_offline_coordinate_query.hpp"
#include <stdexcept>

namespace cx {
namespace {
bool matches_field(const std::optional<std::string> &requested,
                   const std::string &actual) {
    return !requested || *requested == actual;
}
} // namespace

OfflineCoordinateResult catalog_offline_coordinate_query(
    const std::vector<OfflineCoordinateRecord> &records,
    const OfflineCoordinateQuery &query) {
    OfflineCoordinateResult result;
    for (const auto &record : records) {
        if (record.name == query.name &&
            matches_field(query.registry, record.registry) &&
            matches_field(query.version, record.version) &&
            matches_field(query.platform, record.platform) &&
            matches_field(query.variant, record.variant))
            result.matches.push_back(record);
    }
    if (result.matches.size() == 1)
        result.status = OfflineCoordinateStatus::found;
    else if (result.matches.size() > 1)
        result.status = OfflineCoordinateStatus::ambiguous;
    return result;
}

std::vector<OfflineCoordinateRecord> catalog_offline_native_coordinates(
    const std::string &registry, const Json &index) {
    if (!index.is_object() || !index.contains("format") ||
        index.at("format") != "cx-index/1" || !index.contains("packages") ||
        !index.at("packages").is_object())
        throw std::invalid_argument("expected a cx-index/1 document");

    std::vector<OfflineCoordinateRecord> records;
    for (const auto &[name, package] : index.at("packages").items()) {
        const auto &versions = package.at("versions");
        if (!versions.is_array())
            throw std::invalid_argument("expected a versions array for " + name);
        for (const auto &release : versions) {
            OfflineCoordinateRecord record;
            record.registry = registry;
            record.name = name;
            record.version = release.at("version").get<std::string>();
            record.platform = release.at("metadataTarget").get<std::string>();
            record.raw = release;
            records.push_back(record);
        }
    }
    return records;
}

} // namespace cx
