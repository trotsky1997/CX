// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

#include <map>
#include <string>
#include <string_view>

namespace cx::cps {

// Registry entries are explicit caller declarations. A missing backend mapping
// means the feature cannot be translated for that backend.
struct FeatureMapping {
    string language; // "c", "c++", or empty for either
    Strings compile_flags;
    Strings link_flags;
};
using FeatureRegistry = std::map<string, FeatureMapping, std::less<>>;

struct FeatureOptions {
    string backend; // e.g. "gnu", "clang", "msvc"
    string language = "c++";
    FeatureRegistry supported;
};

struct FeatureTranslation {
    Strings compile_flags;
    Strings link_flags;
    Strings enabled;
    Strings disabled;
};

// Translates standard requirements (c_std_N/cxx_std_N) and explicitly
// registered feature names. Requirement spellings may be prefixed with + or -.
// Standard requirements are minimum versions; contradictory requirements and
// language mismatches are errors. Unknown names are never passed through.
Result<FeatureTranslation> translate_features(const Usage&, const FeatureOptions&);

// Add translated arguments to the conventional native_arguments result. The
// result has compileFlags and linkFlags arrays; existing entries are retained.
Result<Json> native_arguments_with_features(const Usage&, const string& backend,
                                             const string& language,
                                             const FeatureRegistry&);

} // namespace cx::cps
