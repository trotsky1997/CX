// SPDX-License-Identifier: Apache-2.0
#include "editor_import_code_action.hpp"
#include "editor_completion_import_edits.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <limits>

namespace cx::editor {
namespace {

bool valid_position(const Json& position) {
    return position.is_object() && position.contains("line") && position.contains("character") &&
        position["line"].is_number_integer() && position["character"].is_number_integer() &&
        position["line"] >= 0 && position["character"] >= 0;
}

bool valid_range(const Json& range) {
    return range.is_object() && range.contains("start") && range.contains("end") &&
        valid_position(range["start"]) && valid_position(range["end"]);
}

// Require a round trip so clamped or otherwise invalid positions cannot target
// a different token. Positions are LSP UTF-16 positions, offsets are bytes.
bool exact_offsets(const string& text, const Json& range, std::size_t& begin, std::size_t& end) {
    if (!valid_range(range)) return false;
    try {
        begin = position_offset(text, range["start"]);
        end = position_offset(text, range["end"]);
        return begin <= end && end <= text.size() &&
            offset_position(text, begin) == range["start"] && offset_position(text, end) == range["end"];
    } catch (const std::exception&) {
        return false;
    }
}

bool supports_document_changes(const Session& session) {
    const Json& caps = session.client_capabilities;
    return caps.is_object() && caps.contains("workspace") && caps["workspace"].is_object() &&
        caps["workspace"].contains("workspaceEdit") && caps["workspace"]["workspaceEdit"].is_object() &&
        caps["workspace"]["workspaceEdit"].contains("documentChanges") &&
        caps["workspace"]["workspaceEdit"]["documentChanges"] == true;
}

Json workspace_edit(const Session& session, const string& uri, const Json& version, const Json& edits) {
    if (supports_document_changes(session)) {
        return {{"documentChanges", Json::array({
            {{"textDocument", {{"uri", uri}, {"version", version}}}, {"edits", edits}}
        })}};
    }
    return {{"changes", {{uri, edits}}}};
}

bool exact_version(const Json& a, const Json& b) {
    const auto representable = [](const Json& value) {
        return value.is_number_integer() && (!value.is_number_unsigned() ||
            value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    };
    return representable(a) && representable(b) && a.get<std::int64_t>() == b.get<std::int64_t>();
}

bool observation_binding(const Session& session, const Json& observation,
                         const string& uri, const Json& document) {
    if (observation.contains("uri") && (!observation.at("uri").is_string() ||
        document_uri_key(observation.at("uri").get<string>()) != uri)) return false;
    if (observation.contains("version") &&
        !exact_version(observation.at("version"), document.at("version"))) return false;
    if (observation.contains("sourceText") && observation.at("sourceText") != document.at("text")) return false;
    if (observation.contains("context")) {
        const auto& context = observation.at("context");
        if (!context.is_object()) return false;
        const auto selected = session.configuration.is_object()
            ? session.configuration.value("cxlsp", Json::object()) : Json::object();
        if (!selected.is_object()) return false;
        for (const char* field : {"target", "profile"})
            if (context.contains(field) &&
                (!context.at(field).is_string() || !selected.contains(field) || selected.at(field) != context.at(field)))
                return false;
    }
    return true;
}

bool known_origin(const Json& origin) {
    if (!origin.is_object() || !origin.contains("kind") || !origin["kind"].is_string()) return false;
    const auto& kind = origin["kind"].get_ref<const string&>();
    if (kind != "module" && kind != "header") return false;
    // The provider supplies the complete origin in the planner's format.
    // The planner decides whether that origin can be imported in this buffer.
    return true;
}

} // namespace

Json editor_import_code_actions(const Session& session, const Json& params) {
    Json actions = Json::array();
    if (!params.is_object() || !params.contains("textDocument") || !params["textDocument"].is_object() ||
        !params["textDocument"].contains("uri") || !params["textDocument"]["uri"].is_string() ||
        !params.contains("range")) return actions;
    if (params.contains("context") && params["context"].is_object() && params["context"].contains("only")) {
        const auto& only = params["context"]["only"];
        if (!only.is_array()) return actions;
        bool allowed = false;
        for (const auto& kind : only) if (kind.is_string() &&
            (kind == "" || kind == "quickfix")) allowed = true;
        if (!allowed) return actions;
    }
    const string uri = document_uri_key(params["textDocument"]["uri"].get<string>());
    const Json* document = editor_document(session.documents, uri);
    if (!document || !document->is_object() || !document->contains("text") ||
        !(*document)["text"].is_string() || !document->contains("version") ||
        !(*document)["version"].is_number_integer()) return actions;
    if (params["textDocument"].contains("version") &&
        (!exact_version(params["textDocument"]["version"], (*document)["version"]))) return actions;
    // Require a snapshot stamp as well as the provider document version.
    if (!session.provider_facts.is_object() || !session.provider_facts.contains("snapshot") ||
        session.provider_facts["snapshot"] != session.snapshot) return actions;
    const Json* facts = current_editor_provider_document(session, uri);
    if (!facts || !exact_version(facts->at("version"), document->at("version")) || !facts->contains("sourceText") || facts->at("sourceText") != document->at("text") ||
        !facts->contains("unresolvedSymbols") || !(*facts)["unresolvedSymbols"].is_array())
        return actions;
    const auto language = facts->value("language", document->value("languageId", string{}));
    const bool c_family = language == "cpp" || language == "cpp2" || language == "c++" || language == "c";
    // An explicitly different source language cannot consume C/C++ header
    // or module proposals. Legacy reports may omit language.
    if (!language.empty() && !c_family) return actions;
    const string& source = (*document)["text"].get_ref<const string&>();
    std::size_t request_begin = 0, request_end = 0;
    if (!exact_offsets(source, params["range"], request_begin, request_end)) return actions;
    Json emitted = Json::array();
    for (const auto& observation : (*facts)["unresolvedSymbols"]) {
        if (!observation.is_object() || !observation.contains("range") || !observation.contains("origin") ||
            !known_origin(observation["origin"]) || !observation_binding(session, observation, uri, *document)) continue;
        if (language == "c" && observation["origin"]["kind"] == "module") continue;
        std::size_t begin = 0, end = 0;
        if (!exact_offsets(source, observation["range"], begin, end) || begin == end) continue;
        // A cursor may sit at the end of the observed token.
        if (request_begin == request_end ? (request_begin < begin || request_begin > end) :
            (request_end <= begin || request_begin >= end)) continue;
        const auto plan = completion_import_edits(source, observation["origin"], begin, end);
        if (!plan.available) continue;
        Json edits = Json::array();
        if (plan.additional.is_array()) edits = plan.additional;
        else if (plan.additional.is_object()) edits.push_back(plan.additional);
        if (!plan.main_prefix.empty()) {
            edits.push_back({{"range", observation["range"]},
                {"newText", plan.main_prefix + source.substr(begin, end - begin)}});
        }
        if (edits.empty()) continue;
        // Deduplicate identical edits even if the provider repeats an observation.
        if (std::find(emitted.begin(), emitted.end(), edits) != emitted.end()) continue;
        emitted.push_back(edits);
        const string& kind = observation["origin"]["kind"].get_ref<const string&>();
        // The planner has validated this explicit origin. Expose its name
        // so alternate header/module proposals remain distinguishable in UI.
        const auto name = observation["origin"].value("name",
            observation["origin"].value(kind == "header" ? "header" : "module", string{}));
        const auto title = (kind == "module" ? "Import module " : "Include header ") + name +
            " for unresolved symbol";
        Json action = {{"title", title}, {"kind", "quickfix"},
            {"edit", workspace_edit(session, uri, (*document)["version"], edits)}};
        actions.push_back(std::move(action));
    }
    return actions;
}

} // namespace cx::editor
