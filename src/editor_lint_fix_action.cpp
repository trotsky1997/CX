// SPDX-License-Identifier: Apache-2.0
#include "editor_lint_fix_action.hpp"
#include <algorithm>
#include <map>
#include <tuple>
#include <vector>

namespace cx::editor {
namespace {

bool quickfix_requested(const Json& params) {
    if (!params.is_object() || !params.contains("context")) return true;
    const auto& context = params["context"];
    if (!context.is_object() || !context.contains("only")) return true;
    const auto& only = context["only"];
    if (!only.is_array()) return false;
    for (const auto& kind : only) {
        if (!kind.is_string()) continue;
        const auto value = kind.get<string>();
        if (value.empty() || value == "quickfix") return true;
    }
    return false;
}

bool fixable_rule(const string& id) {
    for (const auto& rule : lint::rules())
        if (rule.id == id) return rule.supports_fix;
    return false;
}

// Reject byte offsets that cannot be represented exactly as LSP positions,
// including offsets inside a UTF-8 sequence or between CR and LF.
std::optional<Json> exact_position(const string& text, std::size_t offset) {
    if (offset > text.size()) return std::nullopt;
    if (offset < text.size() &&
        (static_cast<unsigned char>(text[offset]) & 0xc0) == 0x80)
        return std::nullopt;
    try {
        auto position = offset_position(text, offset);
        if (position_offset(text, position) != offset) return std::nullopt;
        return position;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

bool same_edit(const lint::Edit& a, const lint::Edit& b) {
    return a.offset == b.offset && a.length == b.length && a.replacement == b.replacement;
}

struct Candidate {
    const lint::Finding* finding;
    Json edit_range;
    bool ambiguous = false;
};

} // namespace

Json editor_lint_fix_actions(const string& uri, const Json& document,
                             const Json& configuration,
                             std::span<const lint::Finding> findings,
                             const Json& params) {
    Json actions = Json::array();
    if (uri.empty() || !document.is_object() || !document.contains("text") ||
        !document["text"].is_string() || !document.contains("version") ||
        !document["version"].is_number_integer() || !editor_lint_enabled(configuration) ||
        !quickfix_requested(params) || !params.is_object() || !params.contains("range"))
        return actions;

    if (params.contains("textDocument")) {
        const auto& requested = params["textDocument"];
        if (!requested.is_object() || !requested.contains("uri") || !requested["uri"].is_string() ||
            document_uri_key(requested["uri"].get<string>()) != document_uri_key(uri))
            return actions;
        if (requested.contains("version") && (!requested["version"].is_number_integer() ||
            requested["version"] != document["version"])) return actions;
    }

    const auto& text = document["text"].get_ref<const string&>();
    std::size_t requested_begin, requested_end;
    try {
        const auto& range = params["range"];
        requested_begin = position_offset(text, range.at("start"));
        requested_end = position_offset(text, range.at("end"));
    } catch (const std::exception&) {
        return actions;
    }
    if (requested_begin > requested_end) return actions;

    // A diagnostic identity must resolve to one explicit edit. Suppress
    // conflicting proposals for the same rule and diagnostic byte range.
    using Key = std::tuple<string, std::size_t, std::size_t>;
    std::map<Key, Candidate> candidates;
    for (const auto& finding : findings) {
        if (!finding.edit || !fixable_rule(finding.rule) ||
            !lint::selected(finding.rule, editor_lint_selection(configuration))) continue;
        if (finding.offset > text.size() || finding.length > text.size() - finding.offset)
            continue;
        const auto finding_end = finding.offset + finding.length;
        // Nonempty source ranges are half-open. Adjacent selections do
        // not select this diagnostic. Preserve point/caret behavior,
        // including insertion diagnostics such as final-newline at EOF.
        if (requested_begin < requested_end && finding.offset < finding_end) {
            if (finding.offset >= requested_end || finding_end <= requested_begin) continue;
        } else if (finding.offset > requested_end || finding_end < requested_begin) continue;
        if (!exact_position(text, finding.offset) || !exact_position(text, finding_end)) continue;
        const auto& edit = *finding.edit;
        if (edit.offset > text.size() || edit.length > text.size() - edit.offset) continue;
        auto start = exact_position(text, edit.offset);
        auto end = exact_position(text, edit.offset + edit.length);
        if (!start || !end) continue;
        if (text.compare(edit.offset, edit.length, edit.replacement) == 0) continue;
        Json range{{"start", *start}, {"end", *end}};
        auto [it, inserted] = candidates.emplace(
            Key{finding.rule, finding.offset, finding.length}, Candidate{&finding, std::move(range)});
        if (!inserted && !same_edit(*it->second.finding->edit, edit))
            it->second.ambiguous = true;
    }

    for (const auto& [key, candidate] : candidates) {
        if (candidate.ambiguous) continue;
        const auto& finding = *candidate.finding;
        const auto& edit = *finding.edit;
        Json edits = Json::array();
        edits.push_back({{"range", candidate.edit_range}, {"newText", edit.replacement}});
        Json changes = Json::array();
        changes.push_back({{"textDocument", {{"uri", uri}, {"version", document["version"]}}},
                           {"edits", std::move(edits)}});
        Json diagnostics = Json::array();
        diagnostics.push_back(editor_lint_diagnostic(text, finding));
        actions.push_back({{"title", "Fix " + finding.rule + ": " + finding.message},
                           {"kind", "quickfix"}, {"diagnostics", std::move(diagnostics)},
                           {"edit", {{"documentChanges", std::move(changes)}}}});
    }
    return actions;
}

} // namespace cx::editor
