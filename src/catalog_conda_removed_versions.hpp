// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Parse one explicit conda-forge repodata snapshot. The result preserves the
// source filename and subdir for every package record, including the package
// build and build_number when present. Removed filenames are reported as
// withdrawal evidence only; this function does not infer withdrawals from
// absent records.
//
// Input must be a repodata object with object-valued "packages" and
// "packages.conda" sections. An optional "removed" array contains native
// package filenames. The caller supplies the snapshot's subdir because it is
// part of the source identity and may not be present on each record.
//
// Caller integration: pass the returned explicit records into the existing
// catalog collection/normalization path, and retain the returned coverage and
// removed evidence with that observation. Use snapshot_delta_transition for
// history and withdrawal decisions; do not treat a missing filename as removed.
Json catalog_conda_removed_versions(const Json& repodata, const string& subdir);

} // namespace cx::upstream_native
