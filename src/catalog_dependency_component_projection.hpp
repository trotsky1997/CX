// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx {

// Project explicit component dependencies from already loaded catalog records.
// Records use a name and a components object keyed by component name.
// Each component may contain a dependencies array of objects with name,
// version, platform and optional fields, or a dependencies object keyed by
// upstream name with a version string or constraint object as its value.
// Unrecognized constraint fields are retained in the constraint member.
// A target is considered present when its package name occurs in the loaded
// records. Presence does not imply version or platform compatibility.
// No files, registries or external processes are accessed.
Json catalog_dependency_component_projection(const Json &catalog_record,
                                             const Json &loaded_records);

} // namespace cx
