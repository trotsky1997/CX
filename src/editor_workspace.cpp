// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "editor_document_coordinates.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t kDefaultMaxDocuments = 1024u;
constexpr std::size_t kDefaultMaxDocumentBytes = 16u * 1024u * 1024u;
constexpr std::size_t kDefaultMaxTotalDocumentBytes = 64u * 1024u * 1024u;

struct DocumentLimits {
    std::size_t max_documents = kDefaultMaxDocuments;
    std::size_t max_document_bytes = kDefaultMaxDocumentBytes;
    std::size_t max_total_bytes = kDefaultMaxTotalDocumentBytes;
};

using namespace coordinate_detail;

string normalize_folder_uri_key(std::string_view uri) {
    string norm = normalize_uri_key(uri);
    while (norm.size() > 8 && norm.back() == '/') {
        if (norm.size() == 10 && is_file_uri(norm) && is_ascii_alpha(norm[8]) && norm[9] == ':') {
            break;
        }
        if (norm.size() == 11 && is_file_uri(norm) && is_ascii_alpha(norm[8]) && norm[9] == ':' &&
            norm[10] == '/') {
            break;
        }
        norm.pop_back();
    }
    return norm;
}

string default_folder_name(std::string_view uri) {
    if (is_file_uri(uri)) {
        const Path p = file_uri_to_path(uri);
        string name = cx::u8(p.filename());
        if (!name.empty()) {
            return name;
        }
        return cx::u8(p);
    }
    const std::size_t slash = uri.rfind('/');
    if (slash != std::string_view::npos && slash + 1 < uri.size()) {
        return string(uri.substr(slash + 1));
    }
    return string(uri);
}

std::optional<std::size_t> read_positive_limit(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || obj.at(key).is_null()) {
        return std::nullopt;
    }
    const auto val = parse_nonneg_u64(obj.at(key), key);
    if (val == 0 || val > std::numeric_limits<std::size_t>::max()) {
        throw RpcFault(-32602, string(key) + " must be a positive integer");
    }
    return static_cast<std::size_t>(val);
}

std::optional<std::size_t> find_limit(const Json& config, const char* camel_key,
                                      const char* snake_key) {
    const char* containers[] = {"limits", "editor", "cx"};
    if (auto v = read_positive_limit(config, camel_key)) {
        return v;
    }
    if (auto v = read_positive_limit(config, snake_key)) {
        return v;
    }
    for (const char* sub : containers) {
        if (config.contains(sub) && config.at(sub).is_object()) {
            if (auto v = read_positive_limit(config.at(sub), camel_key)) {
                return v;
            }
            if (auto v = read_positive_limit(config.at(sub), snake_key)) {
                return v;
            }
        }
    }
    return std::nullopt;
}

DocumentLimits resolve_limits(const Json& config) {
    DocumentLimits limits;
    if (!config.is_object()) {
        return limits;
    }
    if (auto v = find_limit(config, "maxDocuments", "max_documents")) {
        limits.max_documents = *v;
    }
    if (auto v = find_limit(config, "maxDocumentBytes", "max_document_bytes")) {
        limits.max_document_bytes = *v;
    }
    if (auto v = find_limit(config, "maxTotalDocumentBytes", "max_total_document_bytes")) {
        limits.max_total_bytes = *v;
    } else if (auto v2 = find_limit(config, "maxTotalBytes", "max_total_bytes")) {
        limits.max_total_bytes = *v2;
    }
    return limits;
}

std::size_t current_total_document_bytes(const Session& session, const string* exclude_uri = nullptr) {
    std::size_t total = 0;
    if (!session.documents.is_object()) {
        return total;
    }
    for (const auto& [k, doc] : session.documents.items()) {
        if (exclude_uri != nullptr && k == *exclude_uri) {
            continue;
        }
        if (doc.is_object() && doc.contains("text") && doc.at("text").is_string()) {
            const auto len = doc.at("text").get_ref<const string&>().size();
            if (total > std::numeric_limits<std::size_t>::max() - len) {
                return std::numeric_limits<std::size_t>::max();
            }
            total += len;
        }
    }
    return total;
}

void enforce_document_caps(const Session& session, const string& uri, std::size_t new_text_bytes,
                           bool is_new_doc) {
    const DocumentLimits limits = resolve_limits(session.configuration);
    if (is_new_doc && session.documents.is_object() &&
        session.documents.size() >= limits.max_documents) {
        throw RpcFault(-32602, "open document count exceeds configured limit");
    }
    if (new_text_bytes > limits.max_document_bytes) {
        throw RpcFault(-32602, "document size exceeds configured byte limit");
    }
    const std::size_t other_bytes = current_total_document_bytes(session, is_new_doc ? nullptr : &uri);
    if (new_text_bytes > limits.max_total_bytes ||
        other_bytes > limits.max_total_bytes - new_text_bytes) {
        throw RpcFault(-32602, "total workspace document bytes exceed configured limit");
    }
}

void merge_json_object(Json& target, const Json& patch) {
    if (!target.is_object()) {
        target = Json::object();
    }
    for (const auto& [key, val] : patch.items()) {
        if (val.is_object() && target.contains(key) && target.at(key).is_object()) {
            merge_json_object(target.at(key), val);
        } else {
            target[key] = val;
        }
    }
}

void invalidate_stale_facts(Session& session, const string& uri, std::int64_t doc_version,
                            bool text_changed) {
    if (!session.facts.is_object() || !session.facts.contains("documents") ||
        !session.facts.at("documents").is_object()) {
        return;
    }
    Json& fact_docs = session.facts.at("documents");
    const string target_norm = normalize_uri_key(uri);

    std::vector<string> to_erase;
    for (const auto& [fact_uri, fact_doc] : fact_docs.items()) {
        if (fact_uri != uri && normalize_uri_key(fact_uri) != target_norm) {
            continue;
        }
        bool stale = false;
        if (fact_doc.is_object() && fact_doc.contains("version") && !fact_doc.at("version").is_null()) {
            if (fact_doc.at("version").is_number_integer()) {
                const auto fact_ver = parse_i64(fact_doc.at("version"), "facts.version");
                stale = (fact_ver != doc_version);
            } else {
                stale = true;
            }
        } else if (text_changed) {
            stale = true;
        }
        if (stale) {
            to_erase.push_back(fact_uri);
        }
    }
    for (const auto& key : to_erase) {
        fact_docs.erase(key);
    }
}

Json build_fact_capabilities(const Session& session) {
    Json caps = {
        {"positionEncoding", "utf-16"},
        {"textDocumentSync",
         {{"openClose", true}, {"change", 2}, {"save", {{"includeText", true}}}}},
        {"workspace",
         {{"workspaceFolders", {{"supported", true}, {"changeNotifications", true}}}}},
    };

    if (!session.facts.is_object() || !session.facts.contains("documents") ||
        !session.facts.at("documents").is_object()) {
        return caps;
    }

    bool has_symbols = false;
    bool has_hover = false;
    bool has_definition = false;
    bool has_declaration = false;
    bool has_references = false;
    bool has_completion = false;
    bool has_signature = false;
    bool has_rename = false;
    bool has_diagnostics = false;

    if (session.facts.contains("edits") && session.facts.at("edits").is_object() &&
        !session.facts.at("edits").empty()) {
        has_rename = true;
    }

    for (const auto& [_, doc] : session.facts.at("documents").items()) {
        if (!doc.is_object()) {
            continue;
        }
        if (doc.contains("diagnostics") && doc.at("diagnostics").is_array()) {
            has_diagnostics = true;
        }
        if (doc.contains("completions") && doc.at("completions").is_array() &&
            !doc.at("completions").empty()) {
            has_completion = true;
        }
        if (doc.contains("rename") && !doc.at("rename").is_null()) {
            has_rename = true;
        }
        if (doc.contains("symbols") && doc.at("symbols").is_array()) {
            const auto& symbols = doc.at("symbols");
            if (!symbols.empty()) {
                has_symbols = true;
            }
            for (const auto& sym : symbols) {
                if (!sym.is_object()) {
                    continue;
                }
                if (sym.contains("hover") && sym.at("hover").is_string() &&
                    !sym.at("hover").get_ref<const string&>().empty()) {
                    has_hover = true;
                }
                if (sym.contains("definition") && !sym.at("definition").is_null()) {
                    has_definition = true;
                }
                if (sym.contains("declaration") && !sym.at("declaration").is_null()) {
                    has_declaration = true;
                }
                if (sym.contains("references") && sym.at("references").is_array() &&
                    !sym.at("references").empty()) {
                    has_references = true;
                }
                if (sym.contains("completion") && sym.at("completion").is_object() &&
                    !sym.at("completion").empty()) {
                    has_completion = true;
                }
                if (sym.contains("signature") && sym.at("signature").is_object() &&
                    !sym.at("signature").empty()) {
                    has_signature = true;
                }
                if (sym.contains("rename") && !sym.at("rename").is_null()) {
                    has_rename = true;
                }
            }
        }
    }

    if (has_symbols) {
        caps["documentSymbolProvider"] = true;
        caps["workspaceSymbolProvider"] = true;
    }
    if (has_hover) {
        caps["hoverProvider"] = true;
    }
    if (has_definition) {
        caps["definitionProvider"] = true;
    }
    if (has_declaration) {
        caps["declarationProvider"] = true;
    }
    if (has_references) {
        caps["referencesProvider"] = true;
    }
    if (has_completion) {
        caps["completionProvider"] = Json::object();
    }
    if (has_signature) {
        caps["signatureHelpProvider"] = Json::object();
    }
    if (has_rename) {
        caps["renameProvider"] = true;
    }
    if (has_diagnostics) {
        caps["diagnosticProvider"] =
            Json{{"interFileDependencies", false}, {"workspaceDiagnostics", false}};
    }

    return caps;
}

const Json& require_object_params(const Json& params, const char* op_name) {
    if (!params.is_object()) {
        throw RpcFault(-32602, string(op_name) + " params must be an object");
    }
    return params;
}

const string& require_nonempty_string(const Json& obj, const char* key) {
    if (!obj.contains(key) || !obj.at(key).is_string()) {
        throw RpcFault(-32602, string(key) + " must be a string");
    }
    const auto& s = obj.at(key).get_ref<const string&>();
    if (s.empty()) {
        throw RpcFault(-32602, string(key) + " must not be empty");
    }
    return s;
}

Json normalize_workspace_folder_entry(const Json& item) {
    if (!item.is_object()) {
        throw RpcFault(-32602, "workspace folder entry must be an object");
    }
    const string& uri = require_nonempty_string(item, "uri");
    if (is_file_uri(uri)) {
        (void)file_uri_to_path(uri);
    }
    string name;
    if (item.contains("name") && !item.at("name").is_null()) {
        if (!item.at("name").is_string()) {
            throw RpcFault(-32602, "workspace folder name must be a string");
        }
        name = item.at("name").get<string>();
    }
    if (name.empty()) {
        name = default_folder_name(uri);
    }
    return Json{{"uri", uri}, {"name", name}};
}

void update_root_from_folders(Session& session, const Json& folders) {
    if (!folders.is_array()) {
        session.root.clear();
        return;
    }
    for (const auto& folder : folders) {
        if (folder.is_object() && folder.contains("uri") && folder.at("uri").is_string()) {
            const auto& uri = folder.at("uri").get_ref<const string&>();
            if (is_file_uri(uri)) {
                session.root = file_uri_to_path(uri);
                return;
            }
        }
    }
    session.root.clear();
}

Json handle_initialize(Session& session, const Json& params) {
    if (!params.is_null() && !params.is_object()) {
        throw RpcFault(-32602, "initialize params must be an object or null");
    }
    const Json empty = Json::object();
    const Json& p = params.is_object() ? params : empty;

    if (p.contains("capabilities") && !p.at("capabilities").is_null()) {
        if (!p.at("capabilities").is_object()) {
            throw RpcFault(-32602, "capabilities must be an object");
        }
        session.client_capabilities = p.at("capabilities");
    }

    if (p.contains("initializationOptions") && !p.at("initializationOptions").is_null()) {
        if (!p.at("initializationOptions").is_object()) {
            throw RpcFault(-32602, "initializationOptions must be an object");
        }
        Json candidate = session.configuration.is_object() ? session.configuration : Json::object();
        merge_json_object(candidate, p.at("initializationOptions"));
        (void)resolve_limits(candidate);
        session.configuration = std::move(candidate);
    } else if (!session.configuration.is_object()) {
        session.configuration = Json::object();
    }

    bool root_set = false;
    if (p.contains("rootUri") && !p.at("rootUri").is_null()) {
        if (!p.at("rootUri").is_string()) {
            throw RpcFault(-32602, "rootUri must be a string or null");
        }
        const auto& root_uri = p.at("rootUri").get_ref<const string&>();
        if (!root_uri.empty()) {
            session.root = file_uri_to_path(root_uri);
            root_set = true;
        }
    }

    if (p.contains("workspaceFolders") && !p.at("workspaceFolders").is_null()) {
        if (!p.at("workspaceFolders").is_array()) {
            throw RpcFault(-32602, "workspaceFolders must be an array or null");
        }
        Json normalized = Json::array();
        for (const auto& entry : p.at("workspaceFolders")) {
            normalized.push_back(normalize_workspace_folder_entry(entry));
        }
        if (!root_set) {
            update_root_from_folders(session, normalized);
            root_set = !session.root.empty();
        }
        session.configuration["workspaceFolders"] = std::move(normalized);
    }

    if (!root_set && p.contains("rootPath") && !p.at("rootPath").is_null()) {
        if (!p.at("rootPath").is_string()) {
            throw RpcFault(-32602, "rootPath must be a string or null");
        }
        const auto& root_path = p.at("rootPath").get_ref<const string&>();
        if (!root_path.empty()) {
            session.root = cx::path(root_path);
        }
    }

    ++session.snapshot;
    return Json{
        {"capabilities", build_fact_capabilities(session)},
        {"serverInfo", {{"name", "cx-editor"}, {"version", "0.1.0"}}},
    };
}

Json handle_did_open(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "textDocument/didOpen");
    if (!p.contains("textDocument") || !p.at("textDocument").is_object()) {
        throw RpcFault(-32602, "textDocument must be an object");
    }
    const auto& td = p.at("textDocument");
    const string& uri = require_nonempty_string(td, "uri");
    if (!td.contains("languageId") || !td.at("languageId").is_string()) {
        throw RpcFault(-32602, "languageId must be a string");
    }
    const string& language_id = td.at("languageId").get_ref<const string&>();
    if (!td.contains("version")) {
        throw RpcFault(-32602, "version is required");
    }
    const std::int64_t version = parse_i64(td.at("version"), "version");
    if (!td.contains("text") || !td.at("text").is_string()) {
        throw RpcFault(-32602, "text must be a string");
    }
    const string& text = td.at("text").get_ref<const string&>();

    if (!session.documents.is_object()) {
        session.documents = Json::object();
    }
    if (session.documents.contains(uri)) {
        throw RpcFault(-32602, "document is already open: " + uri);
    }

    validate_utf8(text);
    enforce_document_caps(session, uri, text.size(), true);

    session.documents[uri] = Json{
        {"uri", uri},
        {"languageId", language_id},
        {"version", version},
        {"text", text},
    };
    invalidate_stale_facts(session, uri, version, false);
    ++session.snapshot;
    return nullptr;
}

Json handle_did_change(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "textDocument/didChange");
    if (!p.contains("textDocument") || !p.at("textDocument").is_object()) {
        throw RpcFault(-32602, "textDocument must be an object");
    }
    const auto& td = p.at("textDocument");
    const string& uri = require_nonempty_string(td, "uri");
    if (!td.contains("version")) {
        throw RpcFault(-32602, "version is required");
    }
    const std::int64_t new_version = parse_i64(td.at("version"), "version");

    if (!session.documents.is_object() || !session.documents.contains(uri) ||
        !session.documents.at(uri).is_object()) {
        throw RpcFault(-32602, "document is not open: " + uri);
    }
    Json& doc = session.documents.at(uri);
    const std::int64_t current_version = parse_i64(doc.at("version"), "document.version");
    if (new_version <= current_version) {
        throw RpcFault(-32602, "document version must increase monotonically");
    }

    if (!p.contains("contentChanges") || !p.at("contentChanges").is_array()) {
        throw RpcFault(-32602, "contentChanges must be an array");
    }

    string working_text = doc.at("text").get<string>();
    const string original_text = working_text;

    for (const auto& change : p.at("contentChanges")) {
        if (!change.is_object()) {
            throw RpcFault(-32602, "contentChange item must be an object");
        }
        if (!change.contains("text") || !change.at("text").is_string()) {
            throw RpcFault(-32602, "contentChange.text must be a string");
        }
        const string& replacement = change.at("text").get_ref<const string&>();
        validate_utf8(replacement);

        std::optional<std::uint64_t> range_length;
        if (change.contains("rangeLength") && !change.at("rangeLength").is_null()) {
            range_length = parse_nonneg_u64(change.at("rangeLength"), "rangeLength");
        }

        if (change.contains("range") && !change.at("range").is_null()) {
            const auto& range = change.at("range");
            if (!range.is_object() || !range.contains("start") || !range.contains("end")) {
                throw RpcFault(-32602, "contentChange.range must contain start and end");
            }
            const std::size_t start_off = position_offset(working_text, range.at("start"));
            const std::size_t end_off = position_offset(working_text, range.at("end"));
            if (start_off > end_off) {
                throw RpcFault(-32602, "range start exceeds range end");
            }
            const std::size_t removed_len = end_off - start_off;
            if (range_length && *range_length != utf16_length(std::string_view(working_text).substr(start_off, removed_len)))
                throw RpcFault(-32602, "rangeLength does not match UTF-16 range");
            const std::size_t next_len = working_text.size() - removed_len + replacement.size();
            enforce_document_caps(session, uri, next_len, false);
            working_text.replace(start_off, removed_len, replacement);
        } else {
            enforce_document_caps(session, uri, replacement.size(), false);
            working_text = replacement;
        }
    }

    const bool text_changed = (working_text != original_text);
    doc["text"] = std::move(working_text);
    doc["version"] = new_version;
    invalidate_stale_facts(session, uri, new_version, text_changed);
    ++session.snapshot;
    return nullptr;
}

Json handle_did_close(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "textDocument/didClose");
    if (!p.contains("textDocument") || !p.at("textDocument").is_object()) {
        throw RpcFault(-32602, "textDocument must be an object");
    }
    const string& uri = require_nonempty_string(p.at("textDocument"), "uri");
    if (!session.documents.is_object() || !session.documents.contains(uri)) {
        throw RpcFault(-32602, "document is not open: " + uri);
    }
    session.documents.erase(uri);
    ++session.snapshot;
    return nullptr;
}

Json handle_did_save(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "textDocument/didSave");
    if (!p.contains("textDocument") || !p.at("textDocument").is_object()) {
        throw RpcFault(-32602, "textDocument must be an object");
    }
    const string& uri = require_nonempty_string(p.at("textDocument"), "uri");
    if (!session.documents.is_object() || !session.documents.contains(uri) ||
        !session.documents.at(uri).is_object()) {
        throw RpcFault(-32602, "document is not open: " + uri);
    }
    if (p.contains("text") && !p.at("text").is_null()) {
        if (!p.at("text").is_string()) {
            throw RpcFault(-32602, "textDocument/didSave text must be a string");
        }
        const string& saved_text = p.at("text").get_ref<const string&>();
        validate_utf8(saved_text);
        enforce_document_caps(session, uri, saved_text.size(), false);
        Json& doc = session.documents.at(uri);
        if (doc.at("text").get_ref<const string&>() != saved_text) {
            const std::int64_t version = parse_i64(doc.at("version"), "document.version");
            doc["text"] = saved_text;
            invalidate_stale_facts(session, uri, version, true);
            ++session.snapshot;
        }
    }
    return nullptr;
}

Json handle_did_change_configuration(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "workspace/didChangeConfiguration");
    if (!p.contains("settings")) {
        throw RpcFault(-32602, "settings is required");
    }
    const Json& settings = p.at("settings");
    if (settings.is_null()) {
        return nullptr;
    }
    if (!settings.is_object()) {
        throw RpcFault(-32602, "settings must be an object or null");
    }
    Json candidate = session.configuration.is_object() ? session.configuration : Json::object();
    merge_json_object(candidate, settings);
    (void)resolve_limits(candidate);
    if (candidate != session.configuration) {
        session.configuration = std::move(candidate);
        ++session.snapshot;
    }
    return nullptr;
}

Json handle_did_change_workspace_folders(Session& session, const Json& params) {
    const auto& p = require_object_params(params, "workspace/didChangeWorkspaceFolders");
    if (!p.contains("event") || !p.at("event").is_object()) {
        throw RpcFault(-32602, "event must be an object");
    }
    const auto& event = p.at("event");

    Json current = Json::array();
    if (session.configuration.is_object() && session.configuration.contains("workspaceFolders") &&
        session.configuration.at("workspaceFolders").is_array()) {
        current = session.configuration.at("workspaceFolders");
    }
    const Json before = current;
    const Path before_root = session.root;

    if (event.contains("removed") && !event.at("removed").is_null()) {
        if (!event.at("removed").is_array()) {
            throw RpcFault(-32602, "event.removed must be an array");
        }
        std::set<string> remove_keys;
        for (const auto& item : event.at("removed")) {
            const Json norm_entry = normalize_workspace_folder_entry(item);
            remove_keys.insert(normalize_folder_uri_key(norm_entry.at("uri").get_ref<const string&>()));
        }
        Json kept = Json::array();
        for (const auto& existing : current) {
            if (existing.is_object() && existing.contains("uri") && existing.at("uri").is_string()) {
                const string key =
                    normalize_folder_uri_key(existing.at("uri").get_ref<const string&>());
                if (remove_keys.contains(key)) {
                    continue;
                }
            }
            kept.push_back(existing);
        }
        current = std::move(kept);
    }

    if (event.contains("added") && !event.at("added").is_null()) {
        if (!event.at("added").is_array()) {
            throw RpcFault(-32602, "event.added must be an array");
        }
        for (const auto& item : event.at("added")) {
            const Json norm_entry = normalize_workspace_folder_entry(item);
            const string key =
                normalize_folder_uri_key(norm_entry.at("uri").get_ref<const string&>());
            bool replaced = false;
            for (auto& existing : current) {
                if (existing.is_object() && existing.contains("uri") &&
                    existing.at("uri").is_string()) {
                    const string existing_key =
                        normalize_folder_uri_key(existing.at("uri").get_ref<const string&>());
                    if (existing_key == key) {
                        existing = norm_entry;
                        replaced = true;
                        break;
                    }
                }
            }
            if (!replaced) {
                current.push_back(norm_entry);
            }
        }
    }

    if (!session.configuration.is_object()) {
        session.configuration = Json::object();
    }
    session.configuration["workspaceFolders"] = current;
    update_root_from_folders(session, current);

    if (current != before || session.root != before_root) {
        ++session.snapshot;
    }
    return nullptr;
}

} // namespace

string document_file_uri(const Path& file) {
    string name = u8(fs::absolute(file).lexically_normal());
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.empty() || name.front() != '/') name.insert(name.begin(), '/');
    string result = "file://";
    coordinate_detail::append_percent_encoded_path(result, name);
    return coordinate_detail::normalize_uri_key(result);
}

Json workspace_operation(Session& session, const string& operation, const Json& params) {
    if (operation == "initialize") {
        return handle_initialize(session, params);
    }
    if (operation == "textDocument/didOpen") {
        return handle_did_open(session, params);
    }
    if (operation == "textDocument/didChange") {
        return handle_did_change(session, params);
    }
    if (operation == "textDocument/didClose") {
        return handle_did_close(session, params);
    }
    if (operation == "textDocument/didSave") {
        return handle_did_save(session, params);
    }
    if (operation == "workspace/didChangeConfiguration") {
        return handle_did_change_configuration(session, params);
    }
    if (operation == "workspace/didChangeWorkspaceFolders") {
        return handle_did_change_workspace_folders(session, params);
    }
    throw RpcFault(-32601, "unsupported workspace operation: " + operation);
}

} // namespace cx::editor
