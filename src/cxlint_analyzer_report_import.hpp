#pragma once

#include "cxlint.hpp"

#include <cstdint>
#include <cx/json_profile.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {

struct AnalyzerEvidence {
    Finding finding;
    // Owned copies of the original diagnostic and its linked path reason.
    nlohmann::json diagnostic;
    nlohmann::json reason;
};

struct AnalyzerImportResult {
    std::vector<Finding> findings;
    std::vector<AnalyzerEvidence> evidence;
    std::vector<std::string> diagnostics;
};

// Import one explicit CxAanalyzer analyze() report for the selected document.
// Source identity is compared literally. All offsets and lengths are bytes.
// The caller supplies the current owned document's version and byte length.
// No files are accessed and imported findings never contain edits.
AnalyzerImportResult import_analyzer_report(std::string_view current_source,
                                           std::int64_t current_version,
                                           std::size_t source_bytes,
                                           const nlohmann::json& report);

} // namespace cx::lint
