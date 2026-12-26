// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <cx/json_profile.hpp>
namespace cx::fmt::json_detail {
inline nlohmann::json capabilities() {
    return {{"format", "cxfmt-capabilities/1"}, {"engine", "cxfmt"}, {"version", "0.1"},
        {"languages", {{"c", "lexical-layout"}, {"cpp", "lexical-layout"}, {"cpp2", "lexical-layout"}, {"toml", "toml-1.0"}, {"capnp", "lexical-layout"}, {"json", "strict-json-token-preserving-layout"}, {"markdown", "supported-fence-bodies-only"}}},
        {"frontendFeatures", {{"cpp", {"template-argument-layout","module-import-layout","requires-groups","contract-layout","ordinary-operator-layout","protected-macro-spelling"}},
            {"cpp2", {"declaration-colon-layout","function-and-parameter-layout","parameter-passing-modes","trailing-return-layout","module-import-layout","pre-post-contract-layout","source-range-edits"}}}},
        {"semanticParser", false}, {"preprocessor", "preserve-logical-directives"}, {"includeOrder", "preserve"}, {"includeOrderOptions", {"preserve","sort"}}, {"editorConfig", true},
        {"rangeFormatting", true}, {"editEncoding", "utf-8-bytes"}, {"opaqueLiteralContents", true}};
}
inline nlohmann::json range(ByteRange value) { return {{"startByte", value.begin}, {"endByte", value.end}}; }
inline nlohmann::json diagnostics(const std::vector<Diagnostic>& values) {
    auto output = nlohmann::json::array();
    for (const auto& value : values)
        output.push_back({{"code", value.code}, {"message", value.message}, {"severity", value.error ? "error" : "note"},
            {"range", range(value.range)}, {"line", value.position.line}, {"column", value.position.column}});
    return output;
}
inline nlohmann::json edits(const std::vector<Edit>& values) {
    auto output = nlohmann::json::array();
    for (const auto& value : values) output.push_back({{"range", range(value.range)}, {"newText", value.replacement}});
    return output;
}
inline nlohmann::json result(const Result& value) {
    nlohmann::json output{{"ok", value.ok}, {"changed", !value.edits.empty()}, {"edits", edits(value.edits)},
                         {"diagnostics", diagnostics(value.diagnostics)}, {"positionEncoding", "utf-8-bytes"}};
    if (value.effective_range) output["effectiveRange"] = range(*value.effective_range);
    return output;
}
} // namespace cx::fmt::json_detail
