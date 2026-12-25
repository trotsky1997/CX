// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Apply a local patch to a repodata document. The patch is an object containing
// exactly one key, "operations", whose value is an array of objects.
// Each operation has "op" and "filename" string fields. Add and update also
// require an object field named "record". Supported operations are add, update,
// remove and revoke. Filenames select packages or packages.conda by suffix.
//
// Add requires a new filename and a complete name/version/build record.
// Update shallowly replaces supplied record fields; omitted fields survive.
// Previously declared name/version/build/subdir cannot change during update.
// A deliberate replacement under the same filename requires remove then add.
// Remove deletes an existing record. Revoke marks an existing record with
// revoked=true, preserving its metadata and dependencies.
//
// Returns a new document. Invalid input or unsupported operations throw
// std::invalid_argument. Neither input is modified, including on failure.
Json apply_conda_repodata_incremental(const Json& repodata, const Json& patch);

} // namespace cx::upstream_native
