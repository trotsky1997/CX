// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_edits.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <map>
#include <limits>
#include <tuple>
#include <vector>

namespace cx::editor {
namespace {
[[noreturn]] void invalid(const string& message) { throw RpcFault(-32602, message); }

struct PlannedEdit {
    std::size_t begin;
    std::size_t end;
    Json range;
    string new_text;
    Json annotation_id;
};

struct PlannedDocument {
    std::int64_t version;
    std::vector<PlannedEdit> edits;
};

string required_string(const Json& value, const char* key, const string& context) {
    if (!value.is_object() || !value.contains(key) || !value[key].is_string())
        invalid(context + " requires string " + key);
    return value[key].get<string>();
}

std::int64_t edit_version(const Json& value) {
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() &&
         value.get<std::uint64_t>() > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())))
        invalid("Text document edit requires a representable integer version");
    return value.get<std::int64_t>();
}

std::int64_t current_version(const Json& documents, const string& uri, const Json& version) {
    const auto* open=editor_document(documents,uri);
    if(!open)invalid("Workspace edit document is not open");
    const auto& document=*open;
    if (!document.is_object() || !document.contains("text") || !document["text"].is_string() ||
        !document.contains("version") || !document["version"].is_number_integer())
        invalid("Current document requires text and integer version");
    const auto expected = edit_version(version);
    if (edit_version(document["version"]) != expected)
        invalid("Workspace edit is stale for the current document version");
    return expected;
}

bool valid_local_uri(const string& uri, const std::set<string>& local_file_uris) {
    return local_file_uris.contains(uri);
}

Json text_document_change(const string& uri, const PlannedDocument& document) {
    Json edits = Json::array();
    for (const auto& edit : document.edits) {
        Json row{{"range", edit.range}, {"newText", edit.new_text}};
        if (!edit.annotation_id.is_null()) row["annotationId"] = edit.annotation_id;
        edits.push_back(std::move(row));
    }
    return {{"textDocument", {{"uri", uri}, {"version", document.version}}}, {"edits", std::move(edits)}};
}
}

Json plan_workspace_edit(const Json& workspace_edit, const Json& documents,
                         const std::set<string>& local_file_uris) {
    if (!workspace_edit.is_object() || !workspace_edit.contains("documentChanges") ||
        !workspace_edit["documentChanges"].is_array())
        invalid("WorkspaceEdit requires documentChanges array");

    const Json annotations = workspace_edit.contains("changeAnnotations")
        ? workspace_edit.at("changeAnnotations") : Json::object();
    if (!annotations.is_object()) invalid("Workspace edit changeAnnotations must be an object");
    const auto annotation_id = [&](const Json& edit) -> Json {
        if (!edit.contains("annotationId")) return nullptr;
        const auto& id = edit.at("annotationId");
        if (!id.is_string() || !annotations.contains(id.get<string>()))
            invalid("Workspace edit annotation requires a declared ID");
        const auto& annotation = annotations.at(id.get<string>());
        if (!annotation.is_object() || !annotation.contains("label") || !annotation.at("label").is_string() ||
            (annotation.contains("needsConfirmation") && !annotation.at("needsConfirmation").is_boolean()))
            invalid("Workspace edit annotation is malformed");
        return id;
    };

    std::map<string, PlannedDocument> grouped;
    std::vector<Json> renames;
    for (const auto& change : workspace_edit["documentChanges"]) {
        if (!change.is_object()) invalid("Workspace document change must be an object");
        if (change.contains("textDocument")) {
            const auto& text_document = change["textDocument"];
            // Match and group edits by the editor's existing document identity.
            // URI aliases of one open buffer must share overlap/version checks.
            const auto uri = document_uri_key(required_string(text_document, "uri", "Text document edit"));
            if (!change.contains("edits") || !change["edits"].is_array())
                invalid("Text document edit requires edits array");
            const auto version = current_version(documents, uri,
                text_document.is_object() && text_document.contains("version") ? text_document["version"] : Json{});
            const auto& text = editor_document(documents,uri)->at("text").get_ref<const string&>();
            auto [it, inserted] = grouped.emplace(uri, PlannedDocument{version, {}});
            if (!inserted && it->second.version != version) invalid("Conflicting document versions");
            for (const auto& edit : change["edits"]) {
                if (!edit.is_object() || !edit.contains("range") || !edit.contains("newText") || !edit["newText"].is_string())
                    invalid("Text edit requires range and string newText");
                try {
                    const auto begin = position_offset(text, edit["range"].at("start"));
                    const auto end = position_offset(text, edit["range"].at("end"));
                    if (begin > end) invalid("Text edit range is reversed");
                    it->second.edits.push_back({begin, end, edit["range"], edit["newText"].get<string>(), annotation_id(edit)});
                } catch (const RpcFault&) { throw; }
                  catch (const std::exception&) { invalid("Text edit has an invalid LSP range"); }
            }
        } else if (change.contains("kind") && change["kind"] == "rename") {
            const auto old_uri = required_string(change, "oldUri", "RenameFile");
            const auto new_uri = required_string(change, "newUri", "RenameFile");
            if (!valid_local_uri(old_uri, local_file_uris))
                invalid("RenameFile requires an explicit local file identity for oldUri");
            if (new_uri.empty()) invalid("RenameFile requires a non-empty newUri");
            Json rename{{"kind", "rename"}, {"oldUri", old_uri}, {"newUri", new_uri}};
            if (change.contains("options")) rename["options"] = change["options"];
            if (change.contains("annotationId")) rename["annotationId"] = annotation_id(change);
            renames.push_back(std::move(rename));
        } else {
            invalid("Unsupported workspace document change");
        }
    }

    Json planned = Json::array();
    for (auto& [uri, document] : grouped) {
        auto& edits = document.edits;
        std::sort(edits.begin(), edits.end(), [](const PlannedEdit& a, const PlannedEdit& b) {
            return std::tie(a.begin, a.end, a.new_text) < std::tie(b.begin, b.end, b.new_text);
        });
        for (std::size_t i = 1; i < edits.size(); ++i) {
            if (edits[i].begin < edits[i - 1].end ||
                (edits[i].begin == edits[i - 1].begin && edits[i - 1].begin == edits[i - 1].end &&
                 edits[i].begin == edits[i].end))
                invalid("Text edit ranges overlap");
        }
        planned.push_back(text_document_change(uri, document));
    }
    std::sort(renames.begin(), renames.end(), [](const Json& a, const Json& b) {
        return std::tie(a["oldUri"], a["newUri"]) < std::tie(b["oldUri"], b["newUri"]);
    });
    for (auto& rename : renames) planned.push_back(std::move(rename));
    Json result{{"documentChanges", std::move(planned)}};
    if (workspace_edit.contains("changeAnnotations")) result["changeAnnotations"] = annotations;
    return result;
}

} // namespace cx::editor
