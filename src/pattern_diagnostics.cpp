// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include "manifest.hpp"
#include <algorithm>

namespace cx {
namespace {

string safe_pattern_reason(const string &reason) {
    // Callers should supply fixed contextual text, never a pattern or input value.
    string safe;
    safe.reserve(std::min<size_t>(reason.size(), 240));
    for (unsigned char ch : reason) {
        if (safe.size() >= 240) break;
        if (ch < 0x20 || ch == 0x7f) {
            safe.push_back(' ');
        } else {
            safe.push_back(static_cast<char>(ch));
        }
    }
    return safe;
}

Json nearest_pattern_location(const Path &manifest, const string &field) {
    // manifest_location walks the TOML syntax tree and returns the deepest
    // declared node along this path. It understands quoted keys and array
    // indexes, so do not split the path text here: dots and brackets may be
    // part of a quoted TOML key.
    Json best = {{"file", u8(manifest)}, {"field", field}};
    if (manifest.empty()) return best;
    std::vector<Path> files{manifest};
    try {
        for (const auto &file : manifest_files(manifest.parent_path()))
            if (file != manifest) files.push_back(file);
    } catch (const std::exception &) {
    }
    std::size_t depth = 0;
    for (const auto &file : files) {
        try {
            auto location = manifest_location(file, field, false);
            if (!location.is_object()) continue;
            const auto declared = location.value("field", string{});
            if (!best.contains("line") || declared.size() > depth) {
                depth = declared.size();
                best = std::move(location);
            }
            if (declared == field) break;
        } catch (const std::exception &) {
            // A missing or concurrently edited source cannot erase the typed error.
        }
    }
    return best;
}

const char *regex_code(RegexErrorCode code) {
    switch (code) {
    case RegexErrorCode::invalid_pattern: return "invalid_pattern";
    case RegexErrorCode::unsupported_flag: return "unsupported_flag";
    case RegexErrorCode::pattern_limit: return "pattern_limit";
    case RegexErrorCode::input_limit: return "input_limit";
    case RegexErrorCode::capture_limit: return "capture_limit";
    case RegexErrorCode::match_limit: return "match_limit";
    case RegexErrorCode::output_limit: return "output_limit";
    case RegexErrorCode::invalid_range: return "invalid_range";
    case RegexErrorCode::invalid_regex: return "invalid_regex";
    case RegexErrorCode::cancelled: return "cancelled";
    case RegexErrorCode::engine_error: return "engine_error";
    }
    return "engine_error";
}

} // namespace

Json pattern_problem(const Path &manifest, const string &field, const string &reason) {
    return config_pattern_problem(manifest, ConfigPatternError(field, reason));
}

Json config_pattern_problem(const Path &manifest, const ConfigPatternError &error) {
    const auto location = nearest_pattern_location(manifest, error.field);
    const string reason = safe_pattern_reason(error.reason);
    Json diagnostic = {
        {"schema", "cx-config-pattern-diagnostic/1"},
        {"code", "invalid-config-pattern"},
        {"severity", "error"},
        {"message", reason},
        {"title", error.field.empty() ? reason : error.field + ": " + reason},
        {"provider", "cx-config"},
        {"provenance", "config-pattern"},
        {"location", location},
        {"field", error.field},
        {"phase", error.phase},
        // An internal position is present only when the engine marks it known.
        // A TOML declaration position cannot supply a regex error offset.
        {"pattern_offset", "unknown"}
    };
    if (location.is_object()) {
        diagnostic["source"] = location.value("file", u8(manifest));
        for (const char *key : {"line", "column"})
            if (location.contains(key)) diagnostic[key] = location.at(key);
        diagnostic["locationPrecision"] = !location.contains("line") ? "unknown"
            : location.value("field", string{}) == error.field ? "value" : "nearest-declared-field";
    }
    if (error.regex_error) {
        diagnostic["regex_error"] = regex_code(error.regex_error->code);
        if (error.regex_error->has_offset)
            diagnostic["pattern_offset"] = error.regex_error->offset;
    }
    return diagnostic;
}

[[noreturn]] void locate_config_pattern_error(const Path &manifest, const ConfigPatternError &error) {
    auto located = error;
    located.diagnostics = Json::array({config_pattern_problem(manifest, error)});
    throw located;
}

} // namespace cx
