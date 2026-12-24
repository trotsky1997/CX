// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_dependency_report.hpp"

#include <vector>

namespace cx::msvc {

// One explicitly supplied compiler report and its build graph identity.
struct DependencyReportUnit {
    string target;
    string configuration;
    string role;
    Path directory;
    Json document;
    Path source_hint;
};

// Merge loaded reports without accessing the filesystem. Documents may be
// MSVC/P1689 reports or parse_dependency_report results. Records are keyed by
// normalized source, configuration and role. Target names remain provenance.
// The owning result contains records, reports and unresolved. Record facts
// retain distinct values, including conflicting outputs and BMI references.
// Observations identify the original report and its record index. Reports
// retain their original documents, including unrecognized schemas.
Json merge_dependency_reports(const std::vector<DependencyReportUnit>& units);

} // namespace cx::msvc
