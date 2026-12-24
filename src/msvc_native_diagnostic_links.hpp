// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::msvc {

// A mapping explicitly reported by the producer. Coordinates are one-based.
// A zero column denotes an unspecified column and matches only an unspecified
// column in the diagnostic. No interpolation is performed.
struct NativeDiagnosticSourceLink {
    Path generated;
    int generated_line = 0;
    int generated_column = 0;
    Path original;
    int original_line = 0;
    int original_column = 0;
};

struct NativeDiagnosticContext {
    Path directory; // Working directory of the captured action.
    Path unit;      // Explicit translation unit, if known.
    string target;  // Build graph target identity, if known.
    std::vector<NativeDiagnosticSourceLink> source_links;
};

// Owns all returned strings. Parses captured English cl/link output without
// opening files or running tools. Records retain the emitted line as raw.
// Source locations describe the native diagnostic. An original location is
// added only for an explicit, exact source link. Notes following a diagnostic
// are retained in its related array; leading notes remain independent records.
// Paths are resolved lexically against directory. No unit location is inferred.
// Returns {format: "cx-msvc-native-diagnostic-links/1", records: [...]}.
Json native_diagnostic_links(const string& captured, const NativeDiagnosticContext& context);

} // namespace cx::msvc
