// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_dependency_report.hpp"

namespace cx::msvc {

// Apply one MSVC Data or P1689 document to an array of declared source units.
// Each unit requires a source string. An optional object string identifies its
// primary output. Paths are resolved lexically against directory. No files are
// accessed. A report without a source can match only an explicit object.
//
// The result has format cx-msvc-module-batch-apply/1, status ready or error,
// units in normalized source order, reports in producer order, diagnostics,
// and the complete parsed report. Each unit entry contains the original or
// enriched unit, normalized source, status and nullable reportIndex. Each
// report entry contains its index, status and nullable source. Matched units
// retain dependencyFacts and dependencyReportSchema. No IFC path is derived.
// Unmatched units and reports, ambiguous identities, duplicate matches and
// conflicting declarations produce error diagnostics. Invalid input shapes
// and malformed reports use the project's fail() mechanism.
Json module_batch_apply(const Json& units, const Json& document, const Path& directory);

} // namespace cx::msvc
