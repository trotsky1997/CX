// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <optional>
#include <string>
#include <vector>

namespace cx {

// Coordinates are supplied by the local catalog loader. The raw record remains
// unchanged, including provider-specific fields.
struct OfflineCoordinateRecord {
    std::string registry;
    std::string name;
    std::string version;
    std::string platform;
    std::string variant;
    Json raw;
};

struct OfflineCoordinateQuery {
    std::string name;
    std::optional<std::string> registry;
    std::optional<std::string> version;
    std::optional<std::string> platform;
    std::optional<std::string> variant;
};

enum class OfflineCoordinateStatus { missing, found, ambiguous };

struct OfflineCoordinateResult {
    OfflineCoordinateStatus status = OfflineCoordinateStatus::missing;
    std::vector<OfflineCoordinateRecord> matches;
};

// Match supplied coordinates exactly. An omitted field is unrestricted, while
// an explicitly empty field matches only an empty coordinate. Every matching
// record is retained, including records with identical coordinates.
OfflineCoordinateResult catalog_offline_coordinate_query(
    const std::vector<OfflineCoordinateRecord> &records,
    const OfflineCoordinateQuery &query);

// Read the package/version records of an already-loaded cx-index/1 document.
// metadataTarget is retained as the platform coordinate. Native releases have
// no separate variant field in cx-index/1, so their variant is empty.
std::vector<OfflineCoordinateRecord> catalog_offline_native_coordinates(
    const std::string &registry, const Json &index);

} // namespace cx
