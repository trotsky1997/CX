// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_backend.hpp"

namespace cx::msvc {

// Parse an already loaded MSVC dependency report. No files are opened and no
// compiler actions are executed. Relative paths are resolved against directory
// and lexically normalized. source_hint supplies the translation unit source
// when a single P1689 rule omits it. It is never interpreted as an object file.
//
// The returned JSON owns all strings and has this shape
//   format       "cx-msvc-dependency-report/1"
//   schema       "msvc-data" or "p1689"
//   records      array of objects with the following fields
//     source        normalized source path, or null when unavailable
//     primaryOutput normalized object output path, or null when unavailable
//     provides      array of {name, interface, bmi, source}
//     requires      array of {name, bmi, source, lookupMethod}
//     includes      array of normalized direct header paths
//     headerUnits   array of {name, bmi, source, lookupMethod}
//     extra         unrecognized record fields, preserved as JSON
//   extra        unrecognized top-level fields, preserved as JSON
//
// A module name is a logical spelling, including any partition suffix.
// Optional paths and lookup methods are null when absent. A null interface
// means the producer did not specify whether the provider is an interface.
// Requirements with a header lookup method or unique-on-source-path are
// classified as headerUnits. An MSVC ImportedHeaderUnits entry is always a
// header unit. Header paths are never inferred from logical spellings.
//
// These facts can populate module_actions units, but do not themselves assert
// ABI compatibility or supply an IFC output for a provider. The caller must
// supply object paths, toolchain identity and any missing IFC material.
// Unknown schema shapes and invalid field types are reported through fail().
Json parse_dependency_report(const Json& document, const Path& directory,
                             const Path& source_hint = Path{});
// Connect a source-matching report to a declared module unit. Named requirements
// become imports; headers still require explicit ABI-bound header-unit material.
// The descriptor does not grant compatibility to arbitrary reported BMI files.
Json apply_module_dependency_report(const Json& unit, const Json& document, const Path& directory);
// Bind a previously selected normalized record using the same explicit ABI material rules.
Json apply_module_dependency_record(const Json& unit, const Json& record,
                                    const Json& schema, const Path& directory);

} // namespace cx::msvc
