// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "editor_dependency_changes.hpp"
#include "editor_cxtsp.hpp"
#include "editor_cxtsp_readonly.hpp"
#include "editor_current.hpp"
#include "editor_workspace_diagnostic_progress.hpp"
#include "editor_tsp_snapshot_invalidation.hpp"
#include "editor_lint.hpp"
#include <cctype>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

namespace cx::editor {
namespace {

constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;
constexpr int kInternalError = -32603;
constexpr int kServerNotInitialized = -32002;
void advance_lint_snapshot(Json& facts,std::uint64_t before,std::uint64_t after) {
    if(!facts.is_object()) return;
    if(facts.contains("snapshot") && facts["snapshot"]==before) facts["snapshot"]=after;
    if(facts.contains("documents") && facts["documents"].is_object())
        for(auto& document:facts["documents"])
            if(document.is_object() && document.contains("snapshot") && document["snapshot"]==before) document["snapshot"]=after;
}
constexpr int kRequestCancelled = -32800;

bool is_valid_id(const Json& id) {
    return id.is_string() || id.is_number_integer() || id.is_null();
}

string id_key(const Json& id) {
    return id.dump();
}

Json make_result(const Json& id, Json result) {
    return Json{
        {"jsonrpc", "2.0"},
        {"id", id},
        {"result", std::move(result)}
    };
}

Json make_error(const Json& id, int code, const string& message, Json data = nullptr) {
    Json err = {
        {"code", code},
        {"message", message}
    };
    if (!data.is_null()) {
        err["data"] = std::move(data);
    }
    return Json{
        {"jsonrpc", "2.0"},
        {"id", id},
        {"error", std::move(err)}
    };
}

Json make_notification(const string& method, Json params) {
    return Json{
        {"jsonrpc", "2.0"},
        {"method", method},
        {"params", std::move(params)}
    };
}

bool is_ascii_alpha(char ch) {
    const unsigned char u = static_cast<unsigned char>(ch);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

string percent_decode(std::string_view input) {
    string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi = hex_value(input[i + 1]);
            const int lo = hex_value(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

Path uri_to_path(std::string_view uri) {
    constexpr std::string_view kFileScheme = "file://";
    if (!uri.starts_with(kFileScheme)) {
        if (uri.find("://") == std::string_view::npos) {
            return cx::path(string(uri));
        }
        return Path{};
    }

    std::string_view rest = uri.substr(kFileScheme.size());
    string assembled;
    if (rest.starts_with("localhost/")) {
        assembled = string(rest.substr(9));
    } else if (!rest.starts_with('/')) {
        if (rest.size() >= 2 && is_ascii_alpha(rest[0]) && rest[1] == ':') {
            assembled = string(rest);
        } else {
            assembled = "//" + string(rest);
        }
    } else {
        assembled = string(rest);
    }

    string decoded = percent_decode(assembled);
    if (decoded.size() >= 3 && decoded[0] == '/' && is_ascii_alpha(decoded[1]) && decoded[2] == ':') {
        decoded.erase(0, 1);
    }
    return cx::path(decoded);
}

void apply_initialize_params(Session& session, const Json& params) {
    if (params.contains("processId") && !(params["processId"].is_number_integer() || params["processId"].is_null())) {
        throw RpcFault(kInvalidParams, "Invalid processId");
    }
    if (params.contains("capabilities")) {
        if (!params["capabilities"].is_object()) {
            throw RpcFault(kInvalidParams, "Invalid client capabilities");
        }
        session.client_capabilities = params["capabilities"];
    } else {
        session.client_capabilities = Json::object();
    }

    if (params.contains("workspaceFolders") && !(params["workspaceFolders"].is_array() || params["workspaceFolders"].is_null())) {
        throw RpcFault(kInvalidParams, "Invalid workspaceFolders");
    }
    if (params.contains("rootUri") && !(params["rootUri"].is_string() || params["rootUri"].is_null())) {
        throw RpcFault(kInvalidParams, "Invalid rootUri");
    }
    if (params.contains("rootPath") && !(params["rootPath"].is_string() || params["rootPath"].is_null())) {
        throw RpcFault(kInvalidParams, "Invalid rootPath");
    }

    if (!session.root.empty()) {
        return;
    }

    if (params.contains("workspaceFolders") && params["workspaceFolders"].is_array()) {
        for (const auto& folder : params["workspaceFolders"]) {
            if (folder.is_object() && folder.contains("uri") && folder["uri"].is_string()) {
                Path resolved = uri_to_path(folder["uri"].get_ref<const string&>());
                if (!resolved.empty()) {
                    session.root = std::move(resolved);
                    return;
                }
            }
        }
    }

    if (params.contains("rootUri") && params["rootUri"].is_string()) {
        const auto& raw = params["rootUri"].get_ref<const string&>();
        if (!raw.empty()) {
            session.root = uri_to_path(raw);
            return;
        }
    }

    if (params.contains("rootPath") && params["rootPath"].is_string()) {
        const auto& raw = params["rootPath"].get_ref<const string&>();
        if (!raw.empty()) {
            session.root = cx::path(raw);
        }
    }
}

Json build_capabilities(const Session& session) {
    Json caps = {
        {"textDocumentSync", {
            {"openClose", true},
            {"change", 2},
            {"save", {{"includeText", true}}}
        }}
    };

    if (!session.facts.is_object()) {
        return caps;
    }

    const Json& facts = session.facts;
    string language;
    if (facts.contains("language") && facts["language"].is_string()) {
        language = facts["language"].get<string>();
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
    bool has_tsp_types = false;
    bool has_cx_types = false;
    bool has_python_language = (language == "python");
    bool has_cx_language = (language == "cpp" || language == "cpp2");
    bool has_python_paths =
        facts.contains("pythonSearchPaths") && facts["pythonSearchPaths"].is_object() && !facts["pythonSearchPaths"].empty();

    if (facts.contains("documents") && facts["documents"].is_object()) {
        for (const auto& [uri, doc] : facts["documents"].items()) {
            (void)uri;
            if (!doc.is_object()) {
                continue;
            }
            if (doc.contains("language") && doc["language"].is_string()) {
                const auto& doc_lang = doc["language"].get_ref<const string&>();
                if (doc_lang == "python") {
                    has_python_language = true;
                } else if (doc_lang == "cpp" || doc_lang == "cpp2") {
                    has_cx_language = true;
                }
            }
            if (doc.contains("diagnostics") && doc["diagnostics"].is_array()) {
                has_diagnostics = true;
            }
            if (doc.contains("symbols") && doc["symbols"].is_array()) {
                for (const auto& sym : doc["symbols"]) {
                    if (!sym.is_object()) {
                        continue;
                    }
                    has_symbols = true;
                    if (sym.contains("hover") && !sym["hover"].is_null()) {
                        has_hover = true;
                    }
                    if (sym.contains("definition") && !sym["definition"].is_null()) {
                        has_definition = true;
                    }
                    if (sym.contains("declaration") && !sym["declaration"].is_null()) {
                        has_declaration = true;
                    }
                    if (sym.contains("references") && sym["references"].is_array() && !sym["references"].empty()) {
                        has_references = true;
                    }
                    if (sym.contains("completion") && sym["completion"].is_object()) {
                        has_completion = true;
                    }
                    if (sym.contains("signature") && sym["signature"].is_object()) {
                        has_signature = true;
                    }
                    if (sym.contains("rename") && !sym["rename"].is_null()) {
                        has_rename = true;
                    }
                }
            }
            if (doc.contains("types") && doc["types"].is_array()) {
                for (const auto& entry : doc["types"]) {
                    if (!entry.is_object()) {
                        continue;
                    }
                    const bool has_official =
                        (entry.contains("computed") && !entry["computed"].is_null()) ||
                        (entry.contains("declared") && !entry["declared"].is_null()) ||
                        (entry.contains("expected") && !entry["expected"].is_null());
                    if (has_official) {
                        has_tsp_types = true;
                    }
                    if (entry.contains("cx") && !entry["cx"].is_null()) {
                        has_cx_types = true;
                        const auto& extension=entry["cx"];
                        if (extension.is_object() && extension.value("origin",string{})=="cxc.editor-facts.v1" &&
                            extension.contains("declarations") && extension["declarations"].is_array() && !extension["declarations"].empty()) has_declaration=true;
                    }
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
        caps["completionProvider"] = Json{{"resolveProvider", false}};
    }
    if (has_signature) {
        caps["signatureHelpProvider"] = Json::object();
    }
    if (has_rename) {
        caps["renameProvider"] = true;
    }
    if (has_diagnostics) {
        caps["diagnosticProvider"] = Json{
            {"interFileDependencies", false},
            {"workspaceDiagnostics", false}
        };
    }

    Json experimental = Json::object();
    if (has_python_language || has_tsp_types || has_python_paths) {
        experimental["typeServer"] = {
            {"protocolVersion", "0.4.1"},
            {"supported", true},
            {"methods", Json::array({
                "typeServer/getSupportedProtocolVersion",
                "typeServer/getSnapshot",
                "typeServer/getPythonSearchPaths",
                "typeServer/resolveImport",
                "typeServer/getComputedType",
                "typeServer/getDeclaredType",
                "typeServer/getExpectedType"
            })}
        };
    }
    if (has_cx_language || has_cx_types) {
        Json cx_cap = {
            {"supported", true},
            {"typeFacts", has_cx_types},
            {"methods", Json::array({"cx/type"})}
        };
        if (!language.empty() && (language == "cpp" || language == "cpp2")) {
            cx_cap["language"] = language;
        }
        experimental["cx"] = std::move(cx_cap);
    }
    if (!experimental.empty()) {
        caps["experimental"] = std::move(experimental);
    }

    return caps;
}

bool is_workspace_operation(std::string_view method) {
    return method == "textDocument/didOpen" ||
           method == "textDocument/didChange" ||
           method == "textDocument/didClose" ||
           method == "textDocument/didSave" ||
           method == "workspace/didChangeConfiguration" ||
           method == "workspace/didChangeWorkspaceFolders";
}

bool is_feature_candidate(std::string_view method) {
    return method.starts_with("textDocument/") || method.starts_with("workspace/");
}

string extract_uri(const Json& params, const Json& op_result) {
    if (params.is_object()) {
        if (params.contains("textDocument") && params["textDocument"].is_object()) {
            const auto& td = params["textDocument"];
            if (td.contains("uri") && td["uri"].is_string()) {
                return td["uri"].get<string>();
            }
        }
        if (params.contains("uri") && params["uri"].is_string()) {
            return params["uri"].get<string>();
        }
    }
    if (op_result.is_object() && op_result.contains("uri") && op_result["uri"].is_string()) {
        return op_result["uri"].get<string>();
    }
    return {};
}

void append_diagnostics(Json& out, Session& session, const string& uri) {
    Json notifications = diagnostic_notifications(session, uri);
    if (!notifications.is_array()) {
        return;
    }
    for (auto& notif : notifications) {
        if (!notif.is_object()) {
            continue;
        }
        if (!notif.contains("jsonrpc")) {
            notif["jsonrpc"] = "2.0";
        }
        out.push_back(std::move(notif));
    }
}

string fault_message(const RpcFault& fault) {
    if (fault.what() != nullptr && fault.what()[0] != '\0') {
        return string(fault.what());
    }
    return "Request failed";
}

} // namespace

Json lsp_message(Session& session, const Json& message) {
    if (message.is_discarded()) {
        return Json::array({make_error(nullptr, kParseError, "Parse error")});
    }
    if (!message.is_object()) {
        return Json::array({make_error(nullptr, kInvalidRequest, "Invalid Request")});
    }

    bool has_id = false;
    Json id = nullptr;
    if (message.contains("id")) {
        if (!is_valid_id(message["id"])) {
            return Json::array({make_error(nullptr, kInvalidRequest, "Invalid Request")});
        }
        has_id = true;
        id = message["id"];
    }

    if (!message.contains("jsonrpc") || !message["jsonrpc"].is_string() ||
        message["jsonrpc"].get_ref<const string&>() != "2.0") {
        return Json::array({make_error(has_id ? id : Json(nullptr), kInvalidRequest, "Invalid Request")});
    }

    if (!message.contains("method")) {
        if (has_id && (message.contains("result") || message.contains("error"))) {
            return Json::array();
        }
        return Json::array({make_error(has_id ? id : Json(nullptr), kInvalidRequest, "Invalid Request")});
    }
    if (!message["method"].is_string() || message["method"].get_ref<const string&>().empty()) {
        return Json::array({make_error(has_id ? id : Json(nullptr), kInvalidRequest, "Invalid Request")});
    }

    const string& method = message["method"].get_ref<const string&>();
    const bool has_params = message.contains("params");
    if (has_params) {
        const Json& raw_params = message["params"];
        if (!(raw_params.is_object() || raw_params.is_array() || raw_params.is_null())) {
            if (has_id) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            }
            return Json::array();
        }
    }

    if (method == "exit") {
        session.exit = true;
        if (has_id) {
            return Json::array({make_result(id, nullptr)});
        }
        return Json::array();
    }

    if (session.exit) {
        if (has_id) {
            return Json::array({make_error(id, kInvalidRequest, "Server has exited")});
        }
        return Json::array();
    }

    if (!session.initialized) {
        if (method == "initialize") {
            if (!has_id) {
                return Json::array();
            }
            if (has_params && !message["params"].is_object()) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            }
            try {
                const Json params_obj = has_params ? message["params"] : Json::object();
                if (session.read_only_tsp) {
                    if (params_obj.contains("rootUri")&&!params_obj.at("rootUri").is_null() &&
                        (!params_obj.at("rootUri").is_string() ||
                         document_uri_key(params_obj.at("rootUri").get<string>())!=document_uri_key(document_file_uri(session.root))))
                        throw RpcFault(-32602,"Read-only CXTSP connection is bound to the published workspace");
                    session.client_capabilities=params_obj.value("capabilities",Json::object());
                } else if (session.local_provider) {
                    const auto before_snapshot = session.snapshot;
                    const auto before_root = document_uri_key(document_file_uri(session.root));
                    const auto before_context = session.configuration.value("cxlsp", Json::object());
                    (void)workspace_operation(session, "initialize", params_obj);
                    if (before_root == document_uri_key(document_file_uri(session.root)) && before_context == session.configuration.value("cxlsp", Json::object())) {
                        // Loading explicit facts precedes the client's view
                        // initialization. Keep only that exact prior snapshot.
                        advance_lint_snapshot(session.provider_facts, before_snapshot, session.snapshot);
                        advance_lint_snapshot(session.facts, before_snapshot, session.snapshot);
                    } else {
                        session.provider_facts = Json::object(); session.facts = Json::object(); session.analyzer_materials = Json::array();
                    }
                    refresh_local_project(session);
                    refresh_local_documents(session);
                } else {
                    apply_initialize_params(session, params_obj);
                }
                session.initialized = true;
                Json init_result = {
                    {"capabilities", session.native_tsp ? cxtsp_capabilities(session) : session.local_provider ? cxlsp_capabilities(session) : build_capabilities(session)},
                    {"serverInfo", {{"name", session.native_tsp ? "CXTSP" : session.local_provider ? "CXLSP" : "cx-editor"}, {"version", "1"}}}
                };
                return Json::array({make_result(id, std::move(init_result))});
            } catch (const RpcFault& fault) {
                return Json::array({make_error(id, fault.code, fault_message(fault), fault.data)});
            } catch (const Json::type_error&) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            } catch (const Json::out_of_range&) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            } catch (const std::exception&) {
                return Json::array({make_error(id, kInternalError, "Internal error")});
            } catch (...) {
                return Json::array({make_error(id, kInternalError, "Internal error")});
            }
        }
        if (has_id) {
            return Json::array({make_error(id, kServerNotInitialized, "Server not initialized")});
        }
        return Json::array();
    }

    if (session.shutdown) {
        if (has_id) {
            return Json::array({make_error(id, kInvalidRequest, "Server is shutting down")});
        }
        return Json::array();
    }

    if (method == "initialize") {
        if (has_id) {
            return Json::array({make_error(id, kInvalidRequest, "Server already initialized")});
        }
        return Json::array();
    }

    if (method == "initialized") {
        if (has_params && !(message["params"].is_object() || message["params"].is_null())) {
            if (has_id) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            }
            return Json::array();
        }
        if (has_id) {
            return Json::array({make_result(id, nullptr)});
        }
        return Json::array();
    }

    if (method == "$/cancelRequest") {
        if (!has_params || !message["params"].is_object() ||
            !message["params"].contains("id") || !is_valid_id(message["params"]["id"])) {
            if (has_id) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            }
            return Json::array();
        }
        session.cancelled.insert(id_key(message["params"]["id"]));
        if (has_id) {
            return Json::array({make_result(id, nullptr)});
        }
        return Json::array();
    }

    if (has_id) {
        const string key = id_key(id);
        if (session.cancelled.contains(key)) {
            session.cancelled.erase(key);
            return Json::array({make_error(id, kRequestCancelled, "Request cancelled")});
        }
    }

    if (method == "shutdown") {
        if (has_params && !(message["params"].is_object() || message["params"].is_null())) {
            if (has_id) {
                return Json::array({make_error(id, kInvalidParams, "Invalid params")});
            }
            return Json::array();
        }
        if (!has_id) {
            return Json::array();
        }
        session.shutdown = true;
        session.semantic_tokens.clear();
        session.workspace_diagnostic_results = Json::object();
        if(session.type_handles)session.type_handles->clear();
        return Json::array({make_result(id, nullptr)});
    }

    const Json effective_params = (!has_params || message["params"].is_null()) ? Json::object() : message["params"];

    if (session.read_only_tsp && !cxtsp_readonly_method(method)) {
        if(has_id)return Json::array({make_error(id,kInvalidRequest,"Method unavailable on the read-only CXTSP snapshot")});
        return Json::array();
    }
    try {
        if (is_workspace_operation(method)) {
            if (!effective_params.is_object()) {
                if (has_id) {
                    return Json::array({make_error(id, kInvalidParams, "Invalid params")});
                }
                return Json::array();
            }
            const std::uint64_t before_snapshot = session.snapshot;
            bool exact_open = false;
            if (session.local_provider && method == "textDocument/didOpen" && effective_params.contains("textDocument") &&
                effective_params.at("textDocument").is_object() && session.provider_facts.contains("snapshot") && session.provider_facts.at("snapshot") == before_snapshot &&
                session.provider_facts.contains("documents") && session.provider_facts.at("documents").is_object()) {
                const auto& opening = effective_params.at("textDocument");
                if (opening.contains("uri") && opening.at("uri").is_string()) {
                    const auto* supplied = editor_document(session.provider_facts.at("documents"), opening.at("uri").get<string>());
                    exact_open = supplied && supplied->contains("sourceText") && supplied->contains("version") && opening.contains("text") && opening.contains("version") &&
                        supplied->at("sourceText") == opening.at("text") && supplied->at("version") == opening.at("version");
                }
            }
            const auto before_configuration = method=="workspace/didChangeConfiguration" ? session.configuration : Json{};
            Json op_result = workspace_operation(session, method, effective_params);
            if (exact_open && session.snapshot != before_snapshot) {
                // Opening an explicitly stamped unchanged buffer changes view
                // state, not compiler source. This keeps --facts usable without
                // rebinding material for a different text or version.
                advance_lint_snapshot(session.provider_facts, before_snapshot, session.snapshot);
                advance_lint_snapshot(session.facts, before_snapshot, session.snapshot);
            }
            const string changed_uri = extract_uri(effective_params, op_result);
            const bool lint_only = method=="workspace/didChangeConfiguration" &&
                without_editor_lint_settings(before_configuration)==without_editor_lint_settings(session.configuration);
            if(lint_only && session.snapshot!=before_snapshot) {
                // Rule visibility does not change compiler inputs. Retain only
                // reports already bound to the previous current snapshot.
                advance_lint_snapshot(session.provider_facts,before_snapshot,session.snapshot);
                advance_lint_snapshot(session.facts,before_snapshot,session.snapshot);
            }
            if (session.local_provider) {
                if (method == "workspace/didChangeConfiguration" || method == "workspace/didChangeWorkspaceFolders") {
                    if (!lint_only) session.semantic_tokens.clear();
                    if(lint_only) {
                        if(session.project_context.is_object()) session.project_context["snapshot"]=session.snapshot;
                    } else refresh_local_project(session, true);
                    refresh_local_documents(session);
                } else if (method == "textDocument/didClose") {
                    session.semantic_tokens.erase(document_uri_key(changed_uri));
                    session.local_documents.erase(changed_uri);
                    if (session.facts.contains("documents")) session.facts["documents"].erase(changed_uri);
                    if (session.provider_facts.contains("documents")) {
                        std::vector<string> closed;
                        for (const auto& [key, ignored] : session.provider_facts["documents"].items()) {
                            (void)ignored;
                            if (document_uri_key(key) == document_uri_key(changed_uri)) closed.push_back(key);
                        }
                        for (const auto& key : closed) session.provider_facts["documents"].erase(key);
                    }
                    if (session.facts.contains("sourceMaps")) {
                        Json retained = Json::array();
                        for (const auto& mapping : session.facts["sourceMaps"])
                            if (document_uri_key(mapping.value("originalUri", string{})) != document_uri_key(changed_uri)) retained.push_back(mapping);
                        session.facts["sourceMaps"] = std::move(retained);
                    }
                } else if (!changed_uri.empty()) {
                    if ((method == "textDocument/didChange" || method == "textDocument/didSave") && session.snapshot != before_snapshot) {
                        editor_dependency_changes(session, Json::array({{{"uri", changed_uri}}}), false);
                        refresh_local_documents(session);
                    } else refresh_local_document(session, changed_uri);
                }
            }
            if(session.type_handles) session.type_handles->synchronize();
            Json out = Json::array();
            if (has_id) {
                out.push_back(make_result(id, op_result));
            }
            if (session.snapshot > before_snapshot) {
                const string uri = changed_uri;
                if (!uri.empty()) {
                    if (session.local_provider && method == "textDocument/didClose")
                        out.push_back(make_notification("textDocument/publishDiagnostics", {{"uri", uri}, {"diagnostics", Json::array()}}));
                    else append_diagnostics(out, session, uri);
                } else if (session.local_provider) {
                    for (const auto& [open_uri, document] : session.documents.items()) {
                        (void)document;
                        append_diagnostics(out, session, open_uri);
                    }
                }
                {
                    out.push_back(make_notification(
                        "typeServer/snapshotChanged",
                        Json{{"old", before_snapshot}, {"new", session.snapshot}}
                    ));
                }
            }
            return out;
        }

        if(session.local_provider&&method=="workspace/diagnostic"&&has_id&&
           (effective_params.contains("partialResultToken")||effective_params.contains("workDoneToken"))){
            Json out=Json::array();
            auto notify=[&](const Json& notification){out.push_back(notification);};
            auto cancelled=[&]{return session.cancelled.contains(id_key(id));};
            try {
                auto result=native_workspace_diagnostics_with_progress(session,effective_params,notify,cancelled);
                out.push_back(make_result(id,std::move(result)));
            }catch(const RpcFault& fault){
                if(fault.code==kRequestCancelled)session.cancelled.erase(id_key(id));
                out.push_back(make_error(id,fault.code,fault_message(fault),fault.data));
            }
            return out;
        }
        if (session.local_provider) {
            const auto before_snapshot = session.snapshot;
            if (auto result = cxlsp_request(session, method, effective_params)) {
                Json out = Json::array();
                if (has_id) out.push_back(make_result(id, std::move(*result)));
                if (session.snapshot > before_snapshot)
                    out.push_back(make_notification("typeServer/snapshotChanged", {{"old", before_snapshot}, {"new", session.snapshot}}));
                if (session.snapshot > before_snapshot) {
                    const auto workspace = session.client_capabilities.value("workspace", Json::object());
                    for (const auto& family : {string("codeLens"), string("inlayHint")})
                        if (workspace.value(family, Json::object()).value("refreshSupport", false))
                            out.push_back({{"jsonrpc", "2.0"}, {"id", "cxlsp/" + family + "/" + std::to_string(session.snapshot)},
                                {"method", "workspace/" + family + "/refresh"}});
                }
                if (session.snapshot > before_snapshot)
                    for (const auto& [open_uri, document] : session.documents.items()) {
                        (void)document; append_diagnostics(out, session, open_uri);
                    }
                return out;
            }
        }

        if (method.starts_with("typeServer/")) {
            if (!has_id) {
                return Json::array();
            }
            Json res = tsp_request(session, method, effective_params);
            return Json::array({make_result(id, std::move(res))});
        }

        if (method.starts_with("cx/")) {
            Json res = agent_request(session, method, effective_params);
            if (!has_id) {
                return Json::array();
            }
            return Json::array({make_result(id, std::move(res))});
        }

        if (is_feature_candidate(method)) {
            if (!has_id) {
                return Json::array();
            }
            Json res = lsp_features(session, method, effective_params);
            return Json::array({make_result(id, std::move(res))});
        }

        if (has_id) {
            return Json::array({make_error(id, kMethodNotFound, "Method not found")});
        }
        return Json::array();
    } catch (const RpcFault& fault) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, fault.code, fault_message(fault), fault.data)});
    } catch (const Json::parse_error&) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, kParseError, "Parse error")});
    } catch (const Json::type_error&) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, kInvalidParams, "Invalid params")});
    } catch (const Json::out_of_range&) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, kInvalidParams, "Invalid params")});
    } catch (const std::exception&) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, kInternalError, "Internal error")});
    } catch (...) {
        if (!has_id) {
            return Json::array();
        }
        return Json::array({make_error(id, kInternalError, "Internal error")});
    }
}

} // namespace cx::editor
