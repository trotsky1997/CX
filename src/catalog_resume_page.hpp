// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
namespace cx::upstream_native {
struct CatalogResumePageOptions {
    Query query;
    Path state, destination;
    string snapshot;
    bool replace = false, reset = false;
    Bounds bounds;
};
// Writes the owning page before acknowledging its records in the persistent
// cursor. Only explicit local metadata inputs participate; no remote collection.
Json catalog_resume_page(const std::vector<Path>&, const CatalogResumePageOptions&);
}
