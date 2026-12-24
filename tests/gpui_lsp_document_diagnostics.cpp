#include "cx/gpui/lsp_document_diagnostics.hpp"

#include <array>
#include <cstdlib>
#include <string>

using namespace cx::gpui;

namespace {
using Json = cx::json::value;
using Object = cx::json::object;
using Array = cx::json::array;

void require(bool condition) {
    if (!condition) std::abort();
}

Json pos(int line, int character) {
    return Object{{"line", line}, {"character", character}};
}

Json diagnostic(Json start, Json end, Json severity, Json code, std::string message) {
    return Object{{"range", Object{{"start", std::move(start)}, {"end", std::move(end)}}},
                  {"severity", std::move(severity)}, {"code", std::move(code)},
                  {"message", std::move(message)}};
}

Json publication(Array rows, int version = 17, std::string uri = "file:///main.cx") {
    return Object{{"uri", std::move(uri)}, {"version", version},
                  {"diagnostics", std::move(rows)}};
}

void test_projection() {
    DocumentWorkspace workspace;
    auto opened = workspace.open("main", "a\xF0\x9F\x98\x80" "b\nz");
    require(opened.has_value());
    const auto id = *opened;
    const auto version = workspace.document(id)->version();
    DocumentDiagnostics panel(workspace, 4);
    Array rows{
        diagnostic(pos(0, 1), pos(0, 3), 1, "E42", "astral"),
        diagnostic(pos(0, 3), pos(1, 1), 2, -7, "warning"),
        diagnostic(pos(1, 0), pos(1, 1), 3, 123, "information"),
        diagnostic(pos(0, 0), pos(0, 0), 4, "hint", "hint")
    };
    auto result = project_publish_diagnostics(workspace, panel, id, "file:///main.cx",
                                              version, 17, publication(rows));
    require(result.has_value());
    require(panel.status() == DocumentDiagnosticsStatus::current);
    require(panel.record(1) && panel.record(1)->severity == DiagnosticSeverity::error);
    require(panel.record(1)->code == "E42" && panel.record(1)->message == "astral");
    require(panel.record(2) && panel.record(2)->severity == DiagnosticSeverity::warning);
    require(panel.record(2)->code == "-7");
    require(panel.record(3) && panel.record(3)->severity == DiagnosticSeverity::info);
    require(panel.record(3)->code == "123");
    require(panel.record(4) && panel.record(4)->severity == DiagnosticSeverity::info);
    require(panel.select(1));
    const auto target = panel.selected_target();
    require(target && target->document == id && target->version == version);
    require(target->begin == 1 && target->end == 5);
    const auto multi = panel.target(2);
    require(multi && multi->begin == 5 && multi->end == 8);

    Json no_severity = Object{{"range", Object{{"start", pos(0, 0)}, {"end", pos(0, 1)}}},
                              {"message", "default"}};
    require(project_publish_diagnostics(workspace, panel, id, "file:///main.cx", version,
                                        17, publication({no_severity})).has_value());
    require(panel.record(1)->severity == DiagnosticSeverity::info);
    require(panel.record(1)->code.empty());
}

void test_rejection_and_clear() {
    DocumentWorkspace workspace;
    auto opened = workspace.open("main", "a\xF0\x9F\x98\x80" "b");
    require(opened.has_value());
    const auto id = *opened;
    const auto version = workspace.document(id)->version();
    DocumentDiagnostics panel(workspace, 2);
    const Json good = diagnostic(pos(0, 1), pos(0, 3), 1, "E", "original");
    require(project_publish_diagnostics(workspace, panel, id, "file:///main.cx", version,
                                        17, publication({good})).has_value());
    require(panel.select(1));
    const auto revision = panel.state().get().revision;
    auto reject = [&](const Json& params, LspDiagnosticsError expected,
                      std::optional<std::size_t> row = std::nullopt) {
        auto result = project_publish_diagnostics(workspace, panel, id, "file:///main.cx",
                                                  version, 17, params);
        require(!result && result.error().error == expected && result.error().row_index == row);
        require(panel.state().get().revision == revision);
        require(panel.selected_record() && panel.selected_record()->message == "original");
    };
    reject(publication({good}, 17, "file:///MAIN.cx"), LspDiagnosticsError::uri_mismatch);
    reject(publication({good}, 16), LspDiagnosticsError::protocol_version_mismatch);
    reject(Object{{"uri", "file:///main.cx"}, {"diagnostics", Array{good}}},
           LspDiagnosticsError::invalid_params);
    reject(publication({good, diagnostic(pos(0, 2), pos(0, 3), 2, "W", "split")}),
           LspDiagnosticsError::invalid_range, 1);
    reject(publication({good, diagnostic(pos(0, 4), pos(0, 1), 2, "W", "reversed")}),
           LspDiagnosticsError::invalid_range, 1);
    reject(publication({good, diagnostic(pos(1, 0), pos(1, 0), 2, "W", "line")}),
           LspDiagnosticsError::invalid_range, 1);
    reject(publication({good, Object{{"message", 42}}}), LspDiagnosticsError::invalid_diagnostic, 1);
    reject(publication({good, good, good}), LspDiagnosticsError::capacity_exceeded);
    require(project_publish_diagnostics(workspace, panel, id, "file:///main.cx", version,
                                        17, publication({})).has_value());
    require(panel.status() == DocumentDiagnosticsStatus::current);
    require(panel.state().get().visible.empty() && !panel.record(1));

    const std::array edits{SourceEdit{0, 1, "A"}};
    auto edited = workspace.apply_edits(id, version, edits);
    require(edited.has_value() && edited->changed);
    auto stale = project_publish_diagnostics(workspace, panel, id, "file:///main.cx", version,
                                             17, publication({good}));
    require(!stale && stale.error().error == LspDiagnosticsError::workspace_version_mismatch);
    require(stale.error().actual_workspace_version == workspace.document(id)->version());
    require(workspace.close(id, DocumentCloseDecision::discard).has_value());
    auto closed = project_publish_diagnostics(workspace, panel, id, "file:///main.cx", version,
                                              17, publication({}));
    require(!closed && closed.error().error == LspDiagnosticsError::document_not_open);
}

} // namespace

int main() {
    test_projection();
    test_rejection_and_clear();
}
