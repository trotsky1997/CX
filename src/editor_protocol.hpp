// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"
#include "editor_cli.hpp"
#include "editor_semantic_delta.hpp"
#include "filesystem.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::editor {
struct RpcFault : std::runtime_error {
    int code;
    Json data;
    RpcFault(int code, const string& message, Json data = nullptr)
        : std::runtime_error(message), code(code), data(std::move(data)) {}
};
struct LspTools {
    // Return LSP TextEdit[], CodeAction[], or Diagnostic[] respectively.
    // The document contains the current unsaved text, URI and version.
    std::function<Json(const Json&, const Json&, bool)> formatting;
    std::function<Json(const Json&, const Json&)> code_actions;
    std::function<Json(const Json&, const Json&)> diagnostics;
};
class SnapshotHandleStore;
class ProjectContextSelection;
struct Session {
    Path root;
    Json documents = Json::object();
    Json facts = Json::object();
    Json configuration = Json::object();
    Json client_capabilities = Json::object();
    std::uint64_t snapshot = 0;
    bool initialized = false, shutdown = false, exit = false;
    std::set<string> cancelled;
    bool local_provider = false;
    bool native_tsp = false;
    bool read_only_tsp = false;
    Json provider_facts = Json::object();
    Json analyzer_materials = Json::array();
    Json local_documents = Json::object();
    Json project_context = Json::object();
    LspTools local_tools;
    SemanticDeltaCache semantic_tokens;
    Json workspace_diagnostic_results = Json::object();
    std::shared_ptr<SnapshotHandleStore> type_handles;
    std::shared_ptr<ProjectContextSelection> project_selection;
};
struct WireOptions { std::size_t max_header_bytes = 8192, max_message_bytes = 16u*1024u*1024u; };
std::optional<Json> read_message(std::istream&, WireOptions = {});
void write_message(std::ostream&, const Json&, WireOptions = {});
std::size_t position_offset(const string& text, const Json& position);
Json offset_position(const string& text, std::size_t byte_offset);
Json workspace_operation(Session&, const string& operation, const Json& params);
Json lsp_features(Session&, const string& method, const Json& params);
Json lsp_message(Session&, const Json& message);
Json tsp_request(Session&, const string& method, const Json& params);
Json debug_configuration(Session&, const Json& params);
Json normalize_facts(const Json& input);
Json diagnostic_notifications(Session&, const string& uri);
Json agent_request(Session&, const string& method, const Json& params);
string document_uri_key(const string&);
Path document_file_path(const string&);
string document_file_uri(const Path&);
Json local_document_facts(const string& uri, const Json& document);
void refresh_local_project(Session&, bool context_changed = false);
void refresh_local_document(Session&, const string& uri);
void refresh_local_documents(Session&);
Json cxlsp_capabilities(const Session&);
std::optional<Json> cxlsp_location(const Session&, const Json& location);
std::optional<Json> cxlsp_request(Session&, const string& method, const Json& params);
int serve_session(Session&, std::istream&, std::ostream&);
LspTools native_tools();
int cxlsp(const Options&, LspTools);
} // namespace cx::editor
