// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_registry.hpp"
namespace cx {
struct CatalogResolution {
    Registry source;
    Coordinate coordinate;
    Json observation;
};
CatalogResolution resolve_catalog_dependency(const Project &, const Options &, const Registry &,
                                              const Coordinate &, const Json &settings,
                                              const Json &locked = nullptr);
void match_catalog_material(const Json &selection, const Json &material);
}
