// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include "editor_completion_import_edits.hpp"
#include "editor_current.hpp"
#include "editor_document_coordinates.hpp"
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
bool document_symbol_binding(const Json& row, const string& uri, const Json& document) {
    if (!row.is_object()) return false;
    if (row.contains("uri") && (!row.at("uri").is_string() ||
        document_uri_key(row.at("uri").get<string>()) != uri)) return false;
    if (row.contains("version") && (!row.at("version").is_number_integer() ||
        row.at("version") != document.at("version"))) return false;
    return true;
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
Json completion_label_details(const Session& session, const Json& payload) {
    const auto* caps = completion_item_capabilities(session);
    if (!caps || caps->value("labelDetailsSupport", Json(false)) != true ||
        !payload.contains("labelDetails") || !payload.at("labelDetails").is_object()) return nullptr;
    Json details = Json::object();
    const auto& provided = payload.at("labelDetails");
    for (const char* field : {"detail", "description"})
        if (provided.contains(field) && bounded_string(provided.at(field)) &&
            !provided.at(field).get_ref<const string&>().empty() &&
            provided.at(field).get_ref<const string&>().find_first_of("\r\n") == string::npos)
            details[field] = provided.at(field);
    return details.empty() ? Json(nullptr) : details;
}
Json completion_commit_characters(const Session& session, const Json& payload) {
    const auto* caps = completion_item_capabilities(session);
    if (!caps || caps->value("commitCharactersSupport", Json(false)) != true ||
        !payload.contains("commitCharacters") || !payload.at("commitCharacters").is_array()) return nullptr;
    Json characters = Json::array();
    for (const auto& value : payload.at("commitCharacters")) {
        if (!bounded_string(value, 4)) continue;
        try {
            if (coordinate_detail::utf16_length(value.get_ref<const string&>()) != 1) continue;
        } catch (const RpcFault&) { continue; }
        if (std::find(characters.begin(), characters.end(), value) == characters.end())
            characters.push_back(value);
    }
    return characters;
}
Json completion_insert_text_mode(const Session& session, const Json& payload) {
    const auto* caps = completion_item_capabilities(session);
    const auto mode = payload.find("insertTextMode");
    if (!caps || mode == payload.end() || !mode->is_number_integer() ||
        (*mode != 1 && *mode != 2)) return nullptr;
    const auto support = caps->find("insertTextModeSupport");
    if (support == caps->end() || !support->is_object()) return nullptr;
    const auto values = support->find("valueSet");
    if (values == support->end() || !values->is_array()) return nullptr;
    for (const auto& value : *values)
        if (value.is_number_integer() && value == *mode) return *mode;
    return nullptr;
}
Json completion_documentation(const Session& session, const Json& payload) {
    const auto doc = payload.find("documentation");
    if (doc == payload.end()) return nullptr;
    if (doc->is_string()) return *doc;
    if (!doc->is_object() || !doc->contains("kind") || !doc->contains("value") ||
        !doc->at("kind").is_string() || !doc->at("value").is_string()) return nullptr;
    const auto& kind = doc->at("kind");
    if (kind != "plaintext" && kind != "markdown") return nullptr;
    const auto* caps = completion_item_capabilities(session);
    if (caps) {
        const auto formats = caps->find("documentationFormat");
        if (formats != caps->end() && formats->is_array() &&
            std::find(formats->begin(), formats->end(), kind) != formats->end())
            return {{"kind", kind}, {"value", doc->at("value")}};
    }
    // A plain string is valid for older clients; never reinterpret Markdown
    // as plaintext or fabricate a conversion from a provider's sole format.
    return kind == "plaintext" ? doc->at("value") : Json(nullptr);
}
void apply_completion_deprecation(const Session& session, const Json& row, Json& item) {
    const auto* caps = completion_item_capabilities(session);
    if (!caps || !row.contains("deprecated") || !row.at("deprecated").is_boolean() ||
        !row.at("deprecated").get<bool>()) return;
    const auto tags = caps->find("tagSupport");
    if (tags != caps->end() && tags->is_object() && tags->contains("valueSet") && tags->at("valueSet").is_array())
        for (const auto& value : tags->at("valueSet"))
            if (value.is_number_integer() && value == 1) {
                if (!item.contains("tags") || !item.at("tags").is_array()) item["tags"] = Json::array();
                const auto& existing = item.at("tags");
                if (std::none_of(existing.begin(), existing.end(), [](const Json& tag) { return tag.is_number_integer() && tag == 1; }))
                    item["tags"].push_back(1); // CompletionItemTag.Deprecated
                return;
            }
    if (caps->value("deprecatedSupport", Json(false)) == true) item["deprecated"] = true;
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
    case 1: return 17; // File
    case 2: case 3: case 4: return 9; // Module, namespace, package
    case 5: return 7; case 6: return 2; case 7: return 10; case 8: return 5; case 9: return 4;
    case 10: return 13; case 11: return 8; case 12: return 3; case 13: return 6;
    case 14: return 21; case 22: return 20; case 23: return 22; case 24: return 23; case 25: return 24; case 26: return 25;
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
    std::uint64_t index = 0;
    if (signature.contains("activeSignature")) {
        const auto& active = signature.at("activeSignature");
        if (!active.is_number_integer() ||
            (!active.is_number_unsigned() && active.get<std::int64_t>() < 0)) return nullptr;
        index = active.get<std::uint64_t>();
    } else if (signature.at("signatures").size() != 1) return nullptr;
    if (index >= signature.at("signatures").size()) return nullptr;
    const auto& selected = signature.at("signatures")[static_cast<std::size_t>(index)];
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
bool enrich_local_completion_detail(const Session& session, const string& uri,
    const Json& declaration, Json& item) {
    if (!declaration.is_object() || declaration.value("provider", Json{}) != "cxlsp-source" ||
        !declaration.contains("name") || !bounded_string(declaration.at("name")) ||
        !declaration.contains("selectionRange") || !declaration.contains("offset") ||
        !declaration.at("offset").is_number_integer() || !item.is_object() ||
        item.value("label", Json{}) != declaration.at("name") ||
        !item.contains("detail") || !item.at("detail").is_string() ||
        !item.contains("data") || !item.at("data").is_object() ||
        item.at("data").value("provider", Json{}) != "cxlsp-source" ||
        item.at("data").contains("identity") || !session.provider_facts.is_object() ||
        session.provider_facts.value("provider", Json{}) != "cxc" ||
        !session.provider_facts.contains("snapshot") ||
        !session.provider_facts.at("snapshot").is_number_integer() ||
        session.provider_facts.at("snapshot") != session.snapshot) return false;
    const auto* open = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    if (!open || !facts || !open->contains("version") || !open->at("version").is_number_integer() ||
        !facts->contains("version") || !facts->at("version").is_number_integer() ||
        !facts->contains("sourceText") || facts->at("sourceText") != open->at("text") ||
        !facts->contains("types") || !facts->at("types").is_array() ||
        !item.at("data").contains("version") || !item.at("data").at("version").is_number_integer() ||
        item.at("data").at("version") != open->at("version")) return false;
    const auto& text = open->at("text").get_ref<const string&>();
    const auto& name = declaration.at("name").get_ref<const string&>();
    const auto& selection = declaration.at("selectionRange");
    std::size_t begin, end;
    try {
        begin = position_offset(text, selection.at("start"));
        end = position_offset(text, selection.at("end"));
        if (begin >= end || declaration.at("offset") != begin || text.substr(begin, end - begin) != name)
            return false;
    } catch (const std::exception&) { return false; }

    Json selected_identity;
    string selected_spelling;
    for (const auto& row : facts->at("types")) {
        if (!row.is_object() || row.value("range", Json{}) != selection ||
            !row.contains("cx") || !row.at("cx").is_object() ||
            !row.contains("declared") || !row.at("declared").is_object()) continue;
        const auto& meta = row.at("cx");
        const auto& type = row.at("declared");
        if (meta.value("provider", Json{}) != "cxc" || meta.value("origin", Json{}) != "cxc.editor-facts.v1" ||
            meta.value("rangeMeaning", Json{}) != "compiler-identifier-byte-range" ||
            meta.value("observationKind", Json{}) != "declaration" ||
            !meta.contains("physicalRange") || !meta.at("physicalRange").is_object() ||
            !meta.contains("entity") || !meta.at("entity").is_object() ||
            type.value("provider", Json{}) != "cxc" || type.value("kind", Json{}) != "cx.native-type/1" ||
            !type.contains("reportTypeId") || !type.at("reportTypeId").is_number_integer() ||
            type.at("reportTypeId") <= 0 || !type.contains("reportUnit") ||
            !bounded_string(type.at("reportUnit")) || type.at("reportUnit").get_ref<const string&>().empty())
            continue;
        const auto& entity = meta.at("entity");
        const auto& physical = meta.at("physicalRange");
        if (entity.value("identityScope", Json{}) != "report" || entity.value("name", Json{}) != name ||
            entity.value("reportUnit", Json{}) != type.at("reportUnit") ||
            !entity.contains("reportEntityId") || !entity.at("reportEntityId").is_number_integer() ||
            entity.at("reportEntityId") <= 0 || !physical.contains("file") ||
            !physical.at("file").is_string() || !physical.contains("beginByte") ||
            !physical.at("beginByte").is_number_integer() || physical.at("beginByte") != begin ||
            !physical.contains("endByte") || !physical.at("endByte").is_number_integer() ||
            physical.at("endByte") != end) continue;
        try {
            const auto path_name = path(physical.at("file").get_ref<const string&>());
            if (!path_name.is_absolute() ||
                document_uri_key(document_file_uri(path_name.lexically_normal())) != document_uri_key(uri)) continue;
            const auto mapped = cxlsp_location(session, {{"uri", uri}, {"range", selection}});
            if (!mapped || document_uri_key(mapped->at("uri").get<string>()) != document_uri_key(uri) ||
                mapped->at("range") != selection) continue;
        } catch (const std::exception&) { continue; }
        string spelling;
        for (const char* field : {"cppSpelling", "spelling"})
            if (type.contains(field) && bounded_string(type.at(field)) &&
                !type.at(field).get_ref<const string&>().empty()) {
                spelling = type.at(field).get<string>();
                break;
            }
        if (spelling.empty()) continue;
        const auto identity = Json::array({type.at("reportUnit"), entity.at("reportEntityId"), type.at("reportTypeId")});
        if (!selected_identity.is_null() && (selected_identity != identity || selected_spelling != spelling))
            return false;
        selected_identity = identity;
        selected_spelling = std::move(spelling);
    }
    if (selected_identity.is_null()) return false;
    item["detail"] = item.at("detail").get<string>() + " (CXC type: " + selected_spelling + ")";
    return true;
}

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
    const auto* item_caps = completion_item_capabilities(session);
    const bool insert_replace = item_caps && item_caps->value("insertReplaceSupport", Json(false)) == true;
    const auto* properties = resolve_properties(session);
    const auto language = facts->value("language", open.value("languageId", string{}));
    const bool c_family = language == "cpp" || language == "cpp2" || language == "c++" || language == "c";
    auto following = end;
    while (following < text.size()) {
        if (text[following] == ' ' || text[following] == '\t' ||
            (c_family && (text[following] == '\r' || text[following] == '\n'))) {
            ++following;
            continue;
        }
        // C-family comments can separate the callee and an existing opening
        // parenthesis. An incomplete comment does not identify a call.
        if (c_family && text.compare(following, 2, "/*") == 0) {
            const auto close = text.find("*/", following + 2);
            if (close == string::npos) break;
            following = close + 2;
            continue;
        }
        if (c_family && text.compare(following, 2, "//") == 0) {
            following += 2;
            // A physically spliced newline remains inside the line comment.
            // Only a real terminating newline permits subsequent call syntax.
            while (following < text.size()) {
                const auto newline = text.find_first_of("\r\n", following);
                if (newline == string::npos) { following = text.size(); break; }
                const bool spliced = newline > following && text[newline - 1] == '\\';
                following = newline + 1;
                if (text[newline] == '\r' && following < text.size() && text[following] == '\n') ++following;
                if (!spliced) break;
            }
            continue;
        }
        break;
    }
    const bool has_parenthesis = following < text.size() && text[following] == '(';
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
            const auto explicit_format = payload.find("insertTextFormat");
            if (explicit_format != payload.end() &&
                (!explicit_format->is_number_integer() || (*explicit_format != 1 && *explicit_format != 2))) return;
            const bool supplied_snippet = explicit_format != payload.end() && *explicit_format == 2;
            const bool supplied_plain = explicit_format != payload.end() && *explicit_format == 1;
            if (supplied_snippet && (!can_snippet || has_parenthesis)) insertion = payload.value("plainText", row.value("name", label));
            else if (supplied_snippet) format = 2;
            if (!supplied_snippet && !supplied_plain && !call.is_null() && !has_parenthesis && insertion.find('(') == string::npos) {
                if (can_snippet) {
                    insertion = escaped(insertion) + "(";
                    for (std::size_t i = 0; i < parameters.size(); ++i) {
                        if (i) insertion += ", ";
                        insertion += "${" + std::to_string(i + 1) + ":" + escaped(parameters[i]) + "}";
                    }
                    insertion += ")$0"; format = 2;
                } else if (parameters.empty()) insertion += "()";
            }
            if (insertion.empty() || insertion.size() > 16384 || insertion.find('\0') != string::npos) return;
            if (format == 1 && !supplied_plain && insertion.find("${") != string::npos) return;
            insertion = (format == 2 ? escaped(edits.main_prefix) : edits.main_prefix) + insertion;
            const Json replace_range{{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
            Json text_edit{{"newText", insertion}};
            if (insert_replace) {
                text_edit["insert"] = {{"start", replace_range.at("start")}, {"end", offset_position(text, offset)}};
                text_edit["replace"] = replace_range;
            } else text_edit["range"] = replace_range;
            Json item{{"label", label}, {"kind", symbol ? completion_kind(row) : 1}, {"insertTextFormat", format},
                {"textEdit", std::move(text_edit)},
                {"data", {{"provider", session.provider_facts.at("provider")}, {"identity", id}, {"uri", uri}, {"version", open.at("version")},
                    {"snapshot", session.snapshot}, {"completionSource", source}, {"origin", origin}, {"import", edits.reason}}}};
            for (const char* field : {"kind", "detail", "sortText", "filterText", "tags"})
                if (payload.contains(field)) item[field] = payload.at(field);
            if (!item.contains("detail") && row.contains("detail")) item["detail"] = row.at("detail");
            auto documentation = completion_documentation(session, payload);
            if (!documentation.is_null()) item["documentation"] = std::move(documentation);
            apply_completion_deprecation(session, row, item);
            if (item_caps && item_caps->value("preselectSupport", Json(false)) == true &&
                payload.contains("preselect") && payload.at("preselect").is_boolean())
                item["preselect"] = payload.at("preselect");
            auto commit_characters = completion_commit_characters(session, payload);
            if (!commit_characters.is_null()) item["commitCharacters"] = std::move(commit_characters);
            auto insertion_mode = completion_insert_text_mode(session, payload);
            if (!insertion_mode.is_null()) item["insertTextMode"] = std::move(insertion_mode);
            auto label_details = completion_label_details(session, payload);
            if (!label_details.is_null()) item["labelDetails"] = std::move(label_details);
            if (!edits.additional.is_null()) item["additionalTextEdits"] = Json::array({edits.additional});
            const auto key = Json::array({id, label, insertion, format, item.value("detail", Json{}), origin,
                item.value("labelDetails", Json{}), item.value("commitCharacters", Json{}), item.value("insertTextMode", Json{})}).dump();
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
            if (!document_symbol_binding(row, uri, open)) continue;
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
        if (!row->is_object() || (symbols && !document_symbol_binding(*row, uri, *open)))
            throw RpcFault(-32801, "Completion provider row is unavailable");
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
        if (std::string_view(field) == "documentation") {
            auto documentation = completion_documentation(session, payload);
            if (!documentation.is_null()) resolved[field] = std::move(documentation);
        } else if (payload.contains(field)) resolved[field] = payload.at(field);
        else if (std::string_view(field) == "detail" && row->contains(field)) resolved[field] = row->at(field);
    }
    return resolved;
}
}
