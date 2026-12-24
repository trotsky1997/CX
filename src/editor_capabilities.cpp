// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include "editor_protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

// These selectors keep this planner usable with the Session spellings exposed
// by editor_protocol.hpp without making provider facts part of the protocol API.
template <class T>
const Json* facts_of(const T& session) {
    if constexpr (requires { session.providerFacts; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.providerFacts)>, Json>) return &session.providerFacts;
        else return nullptr;
    } else if constexpr (requires { session.provider_facts; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.provider_facts)>, Json>) return &session.provider_facts;
        else return nullptr;
    } else if constexpr (requires { session.facts; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.facts)>, Json>) return &session.facts;
        else return nullptr;
    } else {
        return nullptr;
    }
}

template <class T>
const Json* client_caps_of(const T& session) {
    if constexpr (requires { session.clientCapabilities; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.clientCapabilities)>, Json>) return &session.clientCapabilities;
        else return nullptr;
    } else if constexpr (requires { session.client_capabilities; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.client_capabilities)>, Json>) return &session.client_capabilities;
        else return nullptr;
    } else {
        return nullptr;
    }
}

bool object_has(const Json& value, std::string_view key) {
    return value.is_object() && value.contains(std::string(key)) && !value.at(std::string(key)).is_null();
}

bool any_object_field(const Json& value, std::initializer_list<std::string_view> names) {
    for (const auto name : names) if (object_has(value, name)) return true;
    return false;
}

bool client_supports(const Json* client, std::string_view section, std::string_view field) {
    if (client == nullptr || !client->is_object()) return false;
    const auto caps = client->find("textDocument");
    if (caps == client->end() || !caps->is_object()) return false;
    const auto group = caps->find(std::string(section));
    if (group == caps->end() || !group->is_object()) return false;
    const auto value = group->find(std::string(field));
    if (value == group->end()) return false;
    if (value->is_boolean()) return value->get<bool>();
    return value->is_object() || value->is_array();
}

bool current_document_facts(const Json& facts, const Json& snapshots, std::string_view uri, const Json*& document) {
    if (!facts.is_object() || facts.value("format", std::string{}) != "cx-editor-facts/1") return false;
    const auto docs = facts.find("documents");
    if (docs == facts.end() || !docs->is_object()) return false;
    const auto it = docs->find(std::string(uri));
    if (it == docs->end() || !it->is_object()) return false;
    document = &*it;

    // A snapshot version is authoritative when present. Facts without a version
    // cannot safely enable version-dependent editor requests.
    const auto fact_version = document->find("version");
    if (fact_version == document->end() || !fact_version->is_number_integer()) return false;
    if (snapshots.is_object()) {
        const auto snap = snapshots.find(std::string(uri));
        if (snap != snapshots.end() && snap->is_object()) {
            const auto version = snap->find("version");
            if (version == snap->end() || !version->is_number_integer() || *version != *fact_version) return false;
        }
    }
    return true;
}

bool has_fact_array(const Json& doc, std::string_view field) {
    const auto it = doc.find(std::string(field));
    return it != doc.end() && it->is_array() && !it->empty();
}

bool has_editable_references(const Json& doc) {
    const auto refs = doc.find("references");
    if (refs == doc.end() || !refs->is_array()) return false;
    return std::any_of(refs->begin(), refs->end(), [](const Json& ref) {
        return ref.is_object() && object_has(ref, "uri") && object_has(ref, "range") &&
               (ref.value("editable", false) || object_has(ref, "newText"));
    });
}

bool has_stable_symbols(const Json& doc) {
    const auto symbols = doc.find("symbols");
    if (symbols == doc.end() || !symbols->is_array()) return false;
    return std::any_of(symbols->begin(), symbols->end(), [](const Json& symbol) {
        return symbol.is_object() && object_has(symbol, "id") &&
               (symbol.at("id").is_string() || symbol.at("id").is_number_integer());
    });
}

bool fact_anywhere(const Json& facts, const Json& snapshots, std::string_view field) {
    const auto docs = facts.find("documents");
    if (docs == facts.end() || !docs->is_object()) return false;
    for (auto it = docs->begin(); it != docs->end(); ++it) {
        const Json* current = nullptr;
        if (current_document_facts(facts, snapshots, it.key(), current) && has_fact_array(*current, field)) return true;
    }
    return false;
}

} // namespace

Json negotiated_capabilities(const Session& session) {
    const Json* facts_ptr = facts_of(session);
    const Json empty = Json::object();
    const Json& facts = facts_ptr ? *facts_ptr : empty;
    const Json* client = client_caps_of(session);

    const Json* snapshots_ptr = nullptr;
    if constexpr (requires { session.documents; }) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(session.documents)>, Json>) snapshots_ptr = &session.documents;
    }
    const Json& snapshots = snapshots_ptr ? *snapshots_ptr : empty;

    bool any_current = false;
    bool any_symbols = false;
    bool any_hover = false;
    bool any_navigation = false;
    bool any_references = false;
    bool any_completion = false;
    bool any_signature = false;
    bool any_stable_rename = false;
    bool any_formatting_edits = false;
    bool any_code_action_edits = false;

    const auto fact_docs = facts.is_object() ? facts.find("documents") : Json::const_iterator{};
    if (facts.is_object() && fact_docs != facts.end() && fact_docs->is_object()) {
        for (auto it = fact_docs->begin(); it != fact_docs->end(); ++it) {
            const Json* doc = nullptr;
            if (!current_document_facts(facts, snapshots, it.key(), doc)) continue;
            any_current = true;
            any_symbols |= has_fact_array(*doc, "symbols");
            any_hover |= any_object_field(*doc, {"hover", "hoverContents"});
            any_navigation |= any_object_field(*doc, {"definition", "declaration", "typeDefinition", "implementation"});
            any_references |= has_fact_array(*doc, "references");
            any_completion |= has_fact_array(*doc, "completions") || has_fact_array(*doc, "completionItems");
            any_signature |= has_fact_array(*doc, "signatures") || has_fact_array(*doc, "signatureHelp");
            any_stable_rename |= has_stable_symbols(*doc) && has_editable_references(*doc);
            any_formatting_edits |= has_fact_array(*doc, "formattingEdits");
            any_code_action_edits |= has_fact_array(*doc, "codeActionEdits");
        }
    }

    Json result = Json::object();
    result["positionEncoding"] = "utf-16";
    result["textDocumentSync"] = {{"openClose", true}, {"change", 2}}; // LSP incremental sync
    result["workspace"] = {{"workspaceFolders", {{"supported", true}, {"changeNotifications", true}}}};

    if (any_symbols) {
        result["documentSymbolProvider"] = true;
        if (client_supports(client, "symbol", "hierarchicalDocumentSymbolSupport"))
            result["documentSymbolProvider"] = {{"label", "C++ symbols"}};
        result["workspaceSymbolProvider"] = {{"resolveProvider", false}};
    }
    if (any_hover) result["hoverProvider"] = true;
    if (any_navigation) {
        result["definitionProvider"] = true;
        result["declarationProvider"] = true;
        result["typeDefinitionProvider"] = true;
        result["implementationProvider"] = true;
    }
    if (any_references) result["referencesProvider"] = true;
    if (any_completion) result["completionProvider"] = {{"resolveProvider", false}, {"triggerCharacters", Json::array()}};
    if (any_signature) result["signatureHelpProvider"] = {{"triggerCharacters", Json::array()}};
    if (any_stable_rename) result["renameProvider"] = {{"prepareProvider", false}};
    if (any_formatting_edits) result["documentFormattingProvider"] = true;
    if (any_code_action_edits) result["codeActionProvider"] = {{"codeActionKinds", Json::array()}};

    // Provider diagnostics may be requested as a pull result or emitted as
    // versioned push notifications. Advertise only a mode evidenced in facts.
    const bool pull_diagnostics = fact_anywhere(facts, snapshots, "diagnostics");
    const bool push_diagnostics = any_current && facts.is_object() && object_has(facts, "diagnosticPush");
    if (pull_diagnostics) result["diagnosticProvider"] = {{"identifier", facts.value("provider", std::string("provider"))}, {"interFileDependencies", false}, {"workspaceDiagnostics", false}};
    if (push_diagnostics) result["textDocumentSync"]["save"] = {{"includeText", false}};

    Json experimental = Json::object();
    if (facts.is_object()) {
        if (object_has(facts, "provider")) experimental["provider"] = facts["provider"];
        else experimental["provider"] = "unknown";
    } else {
        experimental["provider"] = "unknown";
    }
    experimental["snapshot"] = any_current;
    experimental["cppTypeFacts"] = fact_anywhere(facts, snapshots, "types");
    experimental["nativeRegexFields"] = fact_anywhere(facts, snapshots, "nativeRegexFields");
    result["experimental"]["cx"] = std::move(experimental);
    return result;
}

} // namespace cx::editor
