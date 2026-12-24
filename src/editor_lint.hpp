// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"
#include "cxlint.hpp"

namespace cx::editor {
inline const Json& editor_lint_settings(const Json& configuration) {
    if(configuration.is_object() && configuration.contains("cxlsp") && configuration["cxlsp"].is_object())
        return configuration["cxlsp"];
    return configuration;
}
inline bool editor_lint_enabled(const Json& configuration) {
    const auto& settings=editor_lint_settings(configuration);
    if(!settings.is_object() || !settings.contains("lint")) return true;
    const auto& value=settings["lint"];
    return !(value.is_boolean() && !value.get<bool>()) &&
        !(value.is_object() && value.contains("enabled") && value["enabled"]==false);
}
inline string editor_lint_selection(const Json& configuration) {
    const auto& settings=editor_lint_settings(configuration);
    if(!settings.is_object() || !settings.contains("lint")) return {};
    const auto& value=settings["lint"];
    if(value.is_string()) return value.get<string>();
    if(value.is_object() && value.contains("rules") && value["rules"].is_string()) return value["rules"].get<string>();
    return {};
}
inline bool editor_lint_diagnostic_selected(const Json& configuration,const Json& diagnostic) {
    if(!diagnostic.is_object() || !diagnostic.contains("source") || !diagnostic["source"].is_string()) return true;
    const auto& source=diagnostic["source"].get_ref<const string&>();
    if(source!="CXLINT" && source!="cxlint") return true;
    if(!editor_lint_enabled(configuration)) return false;
    return !diagnostic.contains("code") || !diagnostic["code"].is_string() ||
        lint::selected(diagnostic["code"].get_ref<const string&>(),editor_lint_selection(configuration));
}
inline Json editor_lint_diagnostic(const string& text,const lint::Finding& finding) {
    if(finding.offset>text.size() || finding.length>text.size()-finding.offset)
        throw RpcFault(-32603,"CXLINT returned an out-of-document diagnostic");
    return {{"range",{{"start",offset_position(text,finding.offset)},{"end",offset_position(text,finding.offset+finding.length)}}},
        {"severity",finding.severity==lint::Severity::error ? 1 : finding.severity==lint::Severity::warning ? 2 : 3},
        {"source","CXLINT"},{"code",finding.rule},{"message",finding.message}};
}
inline Json without_editor_lint_settings(Json configuration) {
    if(!configuration.is_object()) return configuration;
    configuration.erase("lint");
    if(configuration.contains("cxlsp") && configuration["cxlsp"].is_object()) {
        configuration["cxlsp"].erase("lint");
        if(configuration["cxlsp"].empty()) configuration.erase("cxlsp");
    }
    return configuration;
}
} // namespace cx::editor
