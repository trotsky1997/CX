// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include "editor_completion_import_edits.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <cctype>
#include <functional>
#include <set>
namespace cx::editor {
namespace {
bool word(unsigned char c) { return c >= 128 || c == '_' || std::isalnum(c); }
bool bounded_string(const Json& value, std::size_t maximum = 4096) { return value.is_string() && value.get_ref<const string&>().size() <= maximum && value.get_ref<const string&>().find('\0') == string::npos; }
Json identity(const Session& session, const Json& row) {
    if (row.contains("identity") && row.at("identity").is_object()) {
        const auto& value = row.at("identity");
        if (value.contains("provider") && bounded_string(value.at("provider"), 256) && !value.at("provider").get_ref<const string&>().empty() &&
            value.contains("id") && bounded_string(value.at("id")) && !value.at("id").get_ref<const string&>().empty())
            return {{"provider", value.at("provider")}, {"id", value.at("id")}};
    }
    if (row.contains("symbolId") && bounded_string(row.at("symbolId")) && !row.at("symbolId").get_ref<const string&>().empty()) {
        const auto provider = session.provider_facts.value("provider", string{});
        if (!provider.empty()) return {{"provider", provider}, {"id", row.at("symbolId")}};
    }
    return nullptr;
}
const Json* completion_item_capabilities(const Session& session) {
    const auto& root = session.client_capabilities;
    if (!root.is_object() || !root.contains("textDocument") || !root.at("textDocument").is_object()) return nullptr;
    const auto& document = root.at("textDocument");
    if (!document.contains("completion") || !document.at("completion").is_object()) return nullptr;
    const auto& completion = document.at("completion");
    if (!completion.contains("completionItem") || !completion.at("completionItem").is_object()) return nullptr;
    return &completion.at("completionItem");
}
bool snippets(const Session& session) {
    const auto* item = completion_item_capabilities(session);
    return item && item->value("snippetSupport", Json(false)) == true;
}
const Json* resolve_properties(const Session& session) {
    const auto* item = completion_item_capabilities(session);
    if (!item) return nullptr;
    const auto capabilities = item->find("resolveSupport");
    if (capabilities == item->end() || !capabilities->is_object()) return nullptr;
    const auto properties = capabilities->find("properties");
    return properties != capabilities->end() && properties->is_array() ? &*properties : nullptr;
}
bool wants_deferred(const Json* properties, const char* field) {
    return properties && std::find(properties->begin(), properties->end(), Json(field)) != properties->end();
}
constexpr const char* metadata_fields[] = {"detail", "documentation"};

string escaped(const string& value) {
    string result; for (const char c : value) { if (c == '\\' || c == '$' || c == '}') result += '\\'; result += c; } return result;
}
int completion_kind(const Json& row) {
    if (!row.contains("kind") || !row.at("kind").is_number_integer()) return 1;
    switch (row.at("kind").get<int>()) {
    case 2: case 3: return 9;
    case 5: return 7; case 6: return 2; case 8: return 5; case 9: return 4;
    case 10: return 13; case 11: return 8; case 12: return 3; case 13: return 6;
    case 14: return 21; case 22: return 20; case 23: return 22; case 26: return 25;
    default: return 1;
    }
}
bool range_contains(const string& text, const Json& range, std::size_t position) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    const auto begin = position_offset(text, range.at("start")), end = position_offset(text, range.at("end"));
    return begin <= end && begin <= position && position <= end && offset_position(text, begin) == range.at("start") && offset_position(text, end) == range.at("end");
}
bool literal_context(const string& text, const Json& model, std::size_t offset) {
    if (!model.contains("semantic") || !model.at("semantic").is_array()) return false;
    for (const auto& token : model.at("semantic")) {
        if (!token.is_object() || !token.contains("type") || (token.at("type") != 8 && token.at("type") != 10) || !token.contains("range")) continue;
        const auto& range = token.at("range");
        const auto begin = position_offset(text, range.at("start")), end = position_offset(text, range.at("end"));
        if (begin <= offset && offset < end) return true;
    }
    return false;
}
Json signature_call(const Json& row) {
    if (!row.contains("signature") || !row.at("signature").is_object()) return nullptr;
    const auto& signature = row.at("signature");
    if (!signature.contains("signatures") || !signature.at("signatures").is_array() || signature.at("signatures").empty()) return nullptr;
    std::size_t index = 0;
    if (signature.at("signatures").size() != 1) {
        if (!signature.contains("activeSignature") || !signature.at("activeSignature").is_number_integer() ||
            (!signature.at("activeSignature").is_number_unsigned() && signature.at("activeSignature").get<std::int64_t>() < 0)) return nullptr;
        index = signature.at("activeSignature").get<std::size_t>();
    }
    if (index >= signature.at("signatures").size()) return nullptr;
    const auto& selected = signature.at("signatures")[index];
    if (!selected.is_object() || !selected.contains("parameters") || !selected.at("parameters").is_array()) return nullptr;
    // The parameter count is supplied. Signature labels are never parsed for
    // names, types, default expressions, or overload resolution.
    return {{"parameters", selected.at("parameters")}};
}
bool call_parameters(const Json& call, Strings& output) {
    if (!call.is_object() || !call.contains("parameters") || !call.at("parameters").is_array() || call.at("parameters").size() > 64) return false;
    std::size_t index = 0;
    for (const auto& parameter : call.at("parameters")) {
        ++index;
        if (parameter.is_object() && parameter.value("optional", Json(false)) == true && call.value("includeOptional", Json(false)) != true) continue;
        string name = "arg" + std::to_string(index);
        if (parameter.is_string()) { if (!bounded_string(parameter, 256)) return false; name = parameter.get<string>(); }
        else if (parameter.is_object()) {
            for (const char* key : {"placeholder", "name"}) if (parameter.contains(key)) {
                if (!bounded_string(parameter.at(key), 256)) return false;
                name = parameter.at(key).get<string>(); break;
            }
        } else return false;
        if (name.empty() || name.find_first_of("\r\n") != string::npos) return false;
        output.push_back(std::move(name));
    }
    return true;
}
}
bool structured_completion_item(const Json& item) {
    return item.is_object() && ((item.contains("call") && !item.at("call").is_null()) || (item.contains("origin") && !item.at("origin").is_null()));
}
bool completion_snippet_support(const Session& session) { return snippets(session); }
Json provider_symbol_completions(const Session& session, const Json& params, const Json& model) {
    Json items = Json::array(); bool incomplete = false;
    string uri; const auto& open = current_editor_document(session, params, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != open.at("text") ||
        !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot ||
        !params.contains("position")) return {{"isIncomplete", false}, {"items", items}};
    const auto& text = open.at("text").get_ref<const string&>();
    const auto offset = position_offset(text, params.at("position"));
    if (offset_position(text, offset) != params.at("position")) throw RpcFault(-32602, "Completion position must address the exact UTF-16 buffer");
    if (literal_context(text, model, offset)) return {{"isIncomplete", false}, {"items", items}};
    auto begin = offset, end = offset;
    while (begin && word(static_cast<unsigned char>(text[begin - 1]))) --begin;
    while (end < text.size() && word(static_cast<unsigned char>(text[end]))) ++end;
    const auto prefix = text.substr(begin, offset - begin);
    const auto can_snippet = snippets(session);
    const auto* properties = resolve_properties(session);
    auto following = end; while (following < text.size() && (text[following] == ' ' || text[following] == '\t')) ++following;
    const bool has_parenthesis = following < text.size() && text[following] == '(';
    const auto language = facts->value("language", open.value("languageId", string{}));
    std::set<string> seen; std::size_t visited = 0;
    const auto process = [&](const Json& row, const Json& payload, bool symbol, const char* source, const Json& path) {
        if (++visited > 16384 || items.size() >= 256) { incomplete = true; return; }
        try {
            if (!row.is_object() || !payload.is_object()) return;
            if (payload.contains("kind") && (!payload.at("kind").is_number_integer() || payload.at("kind") < 1 || payload.at("kind") > 25)) return;
            const auto id = identity(session, row); if (id.is_null()) return;
            if (row.contains("snapshot") && row.at("snapshot") != session.snapshot) return;
            if (row.contains("textDocument")) {
                const auto& target = row.at("textDocument");
                if (!target.is_object() || !target.contains("uri") || !target.at("uri").is_string() || document_uri_key(target.at("uri").get<string>()) != uri ||
                    (target.contains("version") && target.at("version") != open.at("version"))) return;
            }
            if (row.contains("applicableRange") && !range_contains(text, row.at("applicableRange"), offset)) return;
            if (payload.contains("range") && !range_contains(text, payload.at("range"), offset)) return;
            if (row.contains("context")) {
                const auto& context = row.at("context");
                const auto configuration = session.configuration.value("cxlsp", Json::object());
                if (!context.is_object() || !configuration.is_object()) return;
                for (const char* key : {"target", "profile"}) if (context.contains(key) && (!configuration.contains(key) || context.at(key) != configuration.at(key))) return;
            }
            const auto label = payload.value("label", row.value("name", string{}));
            const auto filter = payload.value("filterText", row.value("name", label));
            if (label.empty() || label.size() > 4096 || filter.size() > 4096 || !filter.starts_with(prefix)) return;
            auto insertion = payload.value("insertText", row.value("name", label));
            if (insertion.empty() || insertion.size() > 16384 || insertion.find('\0') != string::npos) return;
            const auto origin = payload.value("origin", row.value("origin", Json{}));
            if (!origin.is_null() && language != "cpp" && language != "cpp2" && language != "c++" && language != "c") return;
            if (!origin.is_null() && language == "c" && (origin.value("kind", string{}) == "module" || origin.contains("module"))) return;
            const auto edits = completion_import_edits(text, origin, begin, end); if (!edits.available) return;
            auto call = payload.value("call", row.value("call", Json{}));
            if (call.is_null() && symbol) call = signature_call(row);
            Strings parameters; if (!call.is_null() && !call_parameters(call, parameters)) return;
            int format = 1;
            const bool supplied_snippet = payload.value("insertTextFormat", Json(1)) == 2;
            if (supplied_snippet && (!can_snippet || has_parenthesis)) insertion = payload.value("plainText", row.value("name", label));
            else if (supplied_snippet) format = 2;
            if (!supplied_snippet && !call.is_null() && !has_parenthesis && insertion.find('(') == string::npos) {
                if (can_snippet) {
                    insertion = escaped(insertion) + "(";
                    for (std::size_t i = 0; i < parameters.size(); ++i) {
                        if (i) insertion += ", ";
                        insertion += "${" + std::to_string(i + 1) + ":" + escaped(parameters[i]) + "}";
                    }
                    insertion += ")$0"; format = 2;
                } else if (parameters.empty()) insertion += "()";
            }
            if (format == 1 && insertion.find("${") != string::npos) return;
            insertion = (format == 2 ? escaped(edits.main_prefix) : edits.main_prefix) + insertion;
            Json item{{"label", label}, {"kind", symbol ? completion_kind(row) : 1}, {"insertTextFormat", format},
                {"textEdit", {{"range", {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}}}, {"newText", insertion}}},
                {"data", {{"provider", session.provider_facts.at("provider")}, {"identity", id}, {"uri", uri}, {"version", open.at("version")},
                    {"snapshot", session.snapshot}, {"completionSource", source}, {"origin", origin}, {"import", edits.reason}}}};
            for (const char* field : {"kind", "detail", "documentation", "sortText", "filterText", "tags", "preselect", "commitCharacters"})
                if (payload.contains(field)) item[field] = payload.at(field);
            if (!item.contains("detail") && row.contains("detail")) item["detail"] = row.at("detail");
            if (!edits.additional.is_null()) item["additionalTextEdits"] = Json::array({edits.additional});
            const auto key = Json::array({id, label, insertion, item.value("detail", Json{}), origin}).dump();
            if (!seen.insert(key).second) return;
            for (const char* field : metadata_fields)
                if (wants_deferred(properties, field) && item.contains(field)) {
                    item["data"]["cxlspResolvePath"] = path;
                    break;
                }
            items.push_back(std::move(item));
        } catch (const std::exception&) { /* One unsupported provider row cannot emit partial edits. */ }
    };
    const auto workspace = session.provider_facts.find("workspaceCompletions");
    if (workspace != session.provider_facts.end() && workspace->is_array()) {
        for (std::size_t index = 0; index < workspace->size(); ++index) {
            const auto& row = (*workspace)[index];
            const bool wrapped = row.is_object() && row.contains("completion");
            process(row, wrapped ? row.at("completion") : row, wrapped, "workspace", Json::array({index}));
            if (visited > 16384 || items.size() >= 256) break;
        }
    }
    std::function<void(const Json&, const Json&)> symbols = [&](const Json& rows, const Json& prefix) {
        if (!rows.is_array() || prefix.size() >= 33) return;
        for (std::size_t index = 0; index < rows.size(); ++index) {
            const auto& row = rows[index];
            if (!row.is_object()) continue;
            auto path = prefix;
            path.push_back(index);
            if (row.contains("completion")) process(row, row.at("completion"), true, "document-symbol", path);
            if (visited > 16384 || items.size() >= 256) { incomplete = true; break; }
            if (row.contains("children")) symbols(row.at("children"), path);
        }
    };
    if (facts->contains("symbols")) symbols(facts->at("symbols"), Json::array());
    const auto completions = facts->find("completions");
    if (completions != facts->end() && completions->is_array())
        for (std::size_t index = 0; index < completions->size(); ++index) {
            const auto& row = (*completions)[index];
            if (row.is_object()) process(row, row, false, "document-completion", Json::array({index}));
            if (visited > 16384 || items.size() >= 256) break;
        }
    return {{"isIncomplete", incomplete}, {"items", std::move(items)}};
}

void defer_completion_metadata(const Session& session, Json& items) {
    const auto* properties = resolve_properties(session);
    if (!properties) return;
    for (auto& item : items) {
        const auto data = item.find("data");
        if (data == item.end() || !data->is_object() || !data->contains("cxlspResolvePath")) continue;
        for (const char* field : metadata_fields)
            if (wants_deferred(properties, field)) item.erase(field);
    }
}

Json resolve_completion_item(const Session& session, const Json& item) {
    if (!item.is_object() || !item.contains("label") || !bounded_string(item.at("label")))
        throw RpcFault(-32602, "Completion item requires a label");
    const auto data = item.find("data");
    if (data == item.end() || !data->is_object() || !data->contains("cxlspResolvePath")) return item;
    const auto& indexes = data->at("cxlspResolvePath");
    if (data->value("snapshot", Json{}) != session.snapshot ||
        data->value("provider", Json{}) != session.provider_facts.value("provider", Json{}) ||
        !data->contains("uri") || !bounded_string(data->at("uri"), 16384) ||
        !data->contains("identity") || !indexes.is_array() || indexes.empty() || indexes.size() > 33)
        throw RpcFault(-32801, "Completion data belongs to another compiler snapshot");
    const auto uri = document_uri_key(data->at("uri").get<string>());
    const auto* open = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    if (!open || !facts || open->at("version") != data->value("version", Json{}))
        throw RpcFault(-32801, "Completion source has changed");
    const auto source = data->value("completionSource", Json{});
    const bool symbols = source == "document-symbol";
    const Json* rows = nullptr;
    if (source == "workspace" && session.provider_facts.contains("workspaceCompletions"))
        rows = &session.provider_facts.at("workspaceCompletions");
    else if (symbols && facts->contains("symbols")) rows = &facts->at("symbols");
    else if (source == "document-completion" && facts->contains("completions")) rows = &facts->at("completions");
    if (!rows || (!symbols && indexes.size() != 1))
        throw RpcFault(-32801, "Completion provider row is unavailable");
    const Json* row = nullptr;
    for (std::size_t level = 0; level < indexes.size(); ++level) {
        const auto& index = indexes[level];
        if (!rows || !rows->is_array() || !index.is_number_integer() ||
            (!index.is_number_unsigned() && index.get<std::int64_t>() < 0) ||
            index.get<std::uint64_t>() >= rows->size()) throw RpcFault(-32801, "Completion provider row is unavailable");
        row = &(*rows)[index.get<std::size_t>()];
        if (!row->is_object()) throw RpcFault(-32801, "Completion provider row is unavailable");
        rows = row->contains("children") ? &row->at("children") : nullptr;
    }
    if (identity(session, *row) != data->at("identity"))
        throw RpcFault(-32801, "Completion symbol identity has changed");
    const auto& payload = source != "document-completion" && row->contains("completion") ? row->at("completion") : *row;
    if (!payload.is_object() || item.at("label") != payload.value("label", row->value("name", Json{})))
        throw RpcFault(-32801, "Completion label has changed");

    auto resolved = item;
    const auto* properties = resolve_properties(session);
    for (const char* field : metadata_fields) {
        if (!wants_deferred(properties, field)) continue;
        if (payload.contains(field)) resolved[field] = payload.at(field);
        else if (std::string_view(field) == "detail" && row->contains(field)) resolved[field] = row->at(field);
    }
    return resolved;
}
}
