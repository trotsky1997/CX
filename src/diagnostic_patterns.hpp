// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "config_patterns.hpp"

namespace cx {
struct DiagnosticPatternFieldRules {
    string field;
    std::vector<ConfigPattern> include, exclude;
};
struct DiagnosticPatternPolicy {
    std::vector<DiagnosticPatternFieldRules> fields;
    Path root, manifest;
    string field = "selection.diagnostics";
    std::size_t max_results = 0;
    bool active = false;
};

DiagnosticPatternPolicy diagnostic_pattern_policy(const Json &configuration, const Path &root,
                                                   const Path &manifest = {});
Json diagnostic_pattern_view(const Json &records, const DiagnosticPatternPolicy &);
void apply_diagnostic_pattern_policy(Json &records, const DiagnosticPatternPolicy &);
}
