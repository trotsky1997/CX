// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Coordinates supplied by a caller that has already collected declarations.
// Each entry represents one explicitly observed version and variant.
struct XmakeVersionCoordinate {
    string name;
    string version;
    string native_id;
    Json revision = Json::object();
    Json variant = Json::object();
    Json dependencies = Json::array();
    Json metadata = Json::object();
    string source_path;
};

// Collect from the supplied snapshot documents through collect_xmake. Supplement
// its records with statically readable declarations from the same manifests.
CollectionResult collect_xmake_version_coordinates(const CollectionInput&, const Bounds& = {});

// Normalize explicitly collected coordinates without reading or executing files.
CollectionResult collect_xmake_version_coordinates(
    const CollectionInput&, const std::vector<XmakeVersionCoordinate>&, const Bounds& = {});

} // namespace cx::upstream_native
