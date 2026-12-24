#include "cx/gpui/lsp_document_session.hpp"

#include <array>
#include <cstdlib>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {
using Json = cx::json::value;
using Object = cx::json::object;
using Array = cx::json::array;

void require(bool condition) {
    if (!condition) std::abort();
}

const Json& field(const Json& value, const char* key) {
    require(value.is<Object>());
    const auto& object = value.as<Object>();
    const auto it = object.find(key);
    require(it != object.end());
    return it->second;
}

void string_is(const Json& value, const std::string& expected) {
    require(value.is<std::string>() && value.as<std::string>() == expected);
}

void version_is(const Json& value, std::int64_t expected) {
    if (value.is<std::int64_t>()) require(value.as<std::int64_t>() == expected);
    else if (value.is<std::uint64_t>()) require(value.as<std::uint64_t>() == static_cast<std::uint64_t>(expected));
    else std::abort();
}

Json publication(std::string uri, int version) {
    Json row = Object{{"message", "emoji"}, {"severity", 1},
                      {"range", Object{{"start", Object{{"line", 0}, {"character", 1}}},
                                       {"end", Object{{"line", 0}, {"character", 3}}}}}};
    return Object{{"uri", std::move(uri)}, {"version", version}, {"diagnostics", Array{row}}};
}

void check_method(const Json& message, const char* method) {
    string_is(field(message, "jsonrpc"), "2.0");
    string_is(field(message, "method"), method);
}

void test_session() {
    DocumentWorkspace workspace;
    const std::string initial = "a\xF0\x9F\x98\x80" "b\nz";
    auto opened = workspace.open("main", initial);
    require(opened.has_value());
    const auto id = *opened;
    const std::string uri = "file:///Main%20File.cx";
    DocumentDiagnostics panel(workspace);
    std::vector<Json> sent;
    bool accept = false;
    LspDocumentSession session(workspace, [&](const Json& message) {
        if (!accept) return false;
        sent.push_back(message);
        return true;
    });

    auto failed_open = session.open(id, uri, "cx");
    require(!failed_open && failed_open.error().error == LspSessionError::send_failed);
    require(!session.change(id));
    accept = true;
    require(session.open(id, uri, "cx").has_value());
    require(sent.size() == 1);
    check_method(sent.back(), "textDocument/didOpen");
    const auto& opened_doc = field(field(sent.back(), "params"), "textDocument");
    string_is(field(opened_doc, "uri"), uri);
    string_is(field(opened_doc, "languageId"), "cx");
    string_is(field(opened_doc, "text"), initial);
    version_is(field(opened_doc, "version"), 1);
    require(!session.open(id, uri, "cx"));
    auto other = workspace.open("other", "other");
    require(other.has_value());
    auto duplicate = session.open(*other, uri, "cx");
    require(!duplicate && duplicate.error().error == LspSessionError::duplicate_uri);
    require(session.publish(panel, publication(uri, 1)).has_value());
    require(panel.target(1) && panel.target(1)->begin == 1 && panel.target(1)->end == 5);
    require(session.change(id).has_value() && sent.size() == 1);

    const auto version = workspace.document(id)->version();
    const std::array edits{SourceEdit{0, 1, "A"}};
    auto edited = workspace.apply_edits(id, version, edits);
    require(edited && edited->changed);
    auto stale = session.publish(panel, publication(uri, 1));
    require(!stale && stale.error().diagnostics &&
            stale.error().diagnostics->error == LspDiagnosticsError::workspace_version_mismatch);
    accept = false;
    auto failed_change = session.change(id);
    require(!failed_change && failed_change.error().error == LspSessionError::send_failed);
    require(!session.publish(panel, publication(uri, 1)));
    accept = true;
    require(session.change(id).has_value() && sent.size() == 2);
    check_method(sent.back(), "textDocument/didChange");
    const auto& params = field(sent.back(), "params");
    const auto& changed_doc = field(params, "textDocument");
    string_is(field(changed_doc, "uri"), uri);
    version_is(field(changed_doc, "version"), 2);
    const auto& changes = field(params, "contentChanges");
    require(changes.is<Array>() && changes.as<Array>().size() == 1);
    string_is(field(changes.as<Array>().front(), "text"), "A\xF0\x9F\x98\x80" "b\nz");
    require(session.change(id).has_value() && sent.size() == 2);
    auto old = session.publish(panel, publication(uri, 1));
    require(!old && old.error().diagnostics &&
            old.error().diagnostics->error == LspDiagnosticsError::protocol_version_mismatch);
    require(session.publish(panel, publication(uri, 2)).has_value());
    require(panel.source_version() == workspace.document(id)->version());
    require(!session.publish(panel, publication("file:///main%20File.cx", 2)));
    require(!session.publish(panel, Object{{"uri", 7}}));

    accept = false;
    require(!session.close(id));
    require(session.publish(panel, publication(uri, 2)).has_value());
    accept = true;
    require(session.close(id).has_value() && sent.size() == 3);
    check_method(sent.back(), "textDocument/didClose");
    string_is(field(field(field(sent.back(), "params"), "textDocument"), "uri"), uri);
    require(!session.close(id) && !session.change(id));
    require(!session.publish(panel, publication(uri, 2)));
    require(workspace.close(id, DocumentCloseDecision::discard).has_value());
    require(workspace.reopen(id).has_value());
    require(session.open(id, uri, "cx").has_value() && sent.size() == 4);
    version_is(field(field(field(sent.back(), "params"), "textDocument"), "version"), 3);
    require(!session.publish(panel, publication(uri, 2)));
    require(session.publish(panel, publication(uri, 3)).has_value());
}

void test_workspace_mismatch() {
    DocumentWorkspace workspace;
    DocumentWorkspace other;
    auto id = workspace.open("main", "a\xF0\x9F\x98\x80");
    require(id.has_value());
    LspDocumentSession session(workspace, [](const Json&) { return true; });
    require(session.open(*id, "file:///main.cx", "cx").has_value());
    DocumentDiagnostics panel(other);
    auto result = session.publish(panel, publication("file:///main.cx", 1));
    require(!result && result.error().diagnostics &&
            result.error().diagnostics->error == LspDiagnosticsError::workspace_mismatch);
}

} // namespace

int main() {
    test_session();
    test_workspace_mismatch();
}
