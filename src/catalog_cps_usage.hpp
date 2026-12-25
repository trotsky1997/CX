// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx {

// The package is the already-loaded descriptor used to produce the registry
// record. Metadata is the corresponding normalized CX catalog record.
struct CatalogCpsUsageOptions {
    string component;
    string configuration;
    Strings preferences;
    string language = "cpp";
    bool windows = false;
    Json target = Json::object(); // Explicit CPS platform for conditional usage.
};

// Returns a local, serializable usage description. No paths are opened and
// no material is fetched. An empty component uses the registry selection,
// followed by the package's default components.
//
// The result contains registry, material, descriptor, abi and components.
// descriptor and abi are null when unavailable. material is copied from the
// normalized record without changing its status. Explicit name/version coordinates
// in either record (including normalized identity) must match the descriptor exactly.
// Explicit registry provenance and catalog variant descriptor coordinates must
// likewise match their producer path spelling; omitted coordinates stay optional.
// components contains name,
// configuration and CPS usage for each selected component. Conditional usage
// uses the selected configuration, requested language and explicit target.
cps::Result<Json> catalog_cps_usage(const cps::Package &package,
                                     const Json &registry_record,
                                     const Json &catalog_record,
                                     const CatalogCpsUsageOptions &options = {});

} // namespace cx
