#include "cx/gpui/document_diagnostics.hpp"

#include <array>
#include <cstdlib>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {

void require(bool condition) {
    if (!condition) std::abort();
}

void test_projection_and_navigation() {
    DocumentWorkspace workspace;
    auto opened = workspace.open("main", "a\xC3\xA9\nz");
    require(opened.has_value());
    const auto id = *opened;
    const auto version = workspace.document(id)->version();
    DocumentDiagnostics panel(workspace, 4);
    require(panel.status() == DocumentDiagnosticsStatus::empty);

    std::vector<DocumentDiagnosticRecord> records{
        {30, DiagnosticSeverity::info, "I3", 4, 5, "Note"},
        {20, DiagnosticSeverity::warning, "W2", 1, 3, "Unused name"},
        {10, DiagnosticSeverity::error, "E1", 0, 1, "Unknown name"},
        {15, DiagnosticSeverity::error, "E2", 1, 3, "Invalid name"}
    };
    require(panel.replace(id, version, records).has_value());
    records[2].message = "changed by caller";
    require(panel.record(10)->message == "Unknown name");
    require(panel.state().get().visible == std::vector<DiagnosticId>({10, 15, 20, 30}));
    require(panel.select(20));
    auto target = panel.selected_target();
    require(target && target->document == id && target->version == version);
    require(target->begin == 1 && target->end == 3);

    panel.set_filter({DiagnosticSeverity::error, "NAME"});
    require(panel.state().get().visible == std::vector<DiagnosticId>({10, 15}));
    require(!panel.selected_target());
    require(!panel.select(20));
    require(panel.select(15));
    panel.set_filter({std::nullopt, "w2"});
    require(panel.state().get().visible == std::vector<DiagnosticId>({20}));
    require(!panel.selected_record());
    panel.set_filter({});
    require(panel.select(10));
    panel.clear_selection();
    require(!panel.selected_target());
}

void test_atomic_validation() {
    DocumentWorkspace workspace;
    auto opened = workspace.open("utf8", "x\xC3\xA9!");
    require(opened.has_value());
    const auto id = *opened;
    const auto version = workspace.document(id)->version();
    DocumentDiagnostics panel(workspace, 2);
    std::vector<DocumentDiagnosticRecord> good{{1, DiagnosticSeverity::error, "E", 1, 3, "bad"}};
    require(panel.replace(id, version, good).has_value());
    require(panel.select(1));
    const auto revision = panel.state().get().revision;
    auto check_failure = [&](std::vector<DocumentDiagnosticRecord> bad,
                             DocumentDiagnosticsError error, std::size_t index) {
        auto result = panel.replace(id, version, bad);
        require(!result && result.error().error == error && result.error().record_index == index);
        require(panel.state().get().revision == revision);
        require(panel.selected_target().has_value() && panel.record(1)->message == "bad");
    };
    auto bad = good;
    bad[0].id = 0;
    check_failure(bad, DocumentDiagnosticsError::invalid_id, 0);
    bad = good;
    bad.push_back(bad[0]);
    check_failure(bad, DocumentDiagnosticsError::duplicate_id, 1);
    bad = good;
    bad[0].severity = static_cast<DiagnosticSeverity>(99);
    check_failure(bad, DocumentDiagnosticsError::invalid_severity, 0);
    bad = good;
    bad[0].begin = 3;
    bad[0].end = 1;
    check_failure(bad, DocumentDiagnosticsError::invalid_range, 0);
    bad = good;
    bad[0].end = 5;
    check_failure(bad, DocumentDiagnosticsError::invalid_range, 0);
    bad = good;
    bad[0].begin = 2;
    check_failure(bad, DocumentDiagnosticsError::invalid_boundary, 0);
    bad = good;
    bad[0].end = 2;
    check_failure(bad, DocumentDiagnosticsError::invalid_boundary, 0);
    bad = good;
    bad.resize(3);
    auto overflow = panel.replace(id, version, bad);
    require(!overflow && overflow.error().error == DocumentDiagnosticsError::capacity_exceeded);
    require(panel.state().get().revision == revision);
    good[0].begin = good[0].end = 4;
    require(panel.replace(id, version, good).has_value());
    require(panel.selected_target()->begin == 4);
}

void test_workspace_lifecycle() {
    DocumentWorkspace workspace;
    DocumentDiagnostics panel(workspace);
    std::vector<DocumentDiagnosticsSnapshot> events;
    auto subscription = panel.subscribe([&](const auto& snapshot) { events.push_back(snapshot); });
    auto opened = workspace.open("first", "abc");
    require(opened.has_value());
    const auto id = *opened;
    const auto version = workspace.document(id)->version();
    std::vector<DocumentDiagnosticRecord> records{
        {1, DiagnosticSeverity::error, "E", 0, 1, "first"},
        {2, DiagnosticSeverity::warning, "W", 1, 3, "second"}
    };
    require(panel.replace(id, version, records).has_value());
    require(panel.select(2));
    auto other = workspace.open("other", "xyz");
    require(other.has_value());
    require(panel.state().get().workspace_active == *other);
    require(panel.target(2).has_value());
    require(workspace.select(id).has_value());
    const std::array edits{SourceEdit{0, 1, "A"}};
    auto edited = workspace.apply_edits(id, version, edits);
    require(edited.has_value() && edited->changed);
    require(panel.status() == DocumentDiagnosticsStatus::stale);
    require(panel.state().get().visible.empty());
    require(!panel.target(1) && !panel.selected_target() && !panel.select(2));
    auto rejected = panel.replace(id, version, records);
    require(!rejected && rejected.error().error == DocumentDiagnosticsError::stale_version);
    const auto next_version = workspace.document(id)->version();
    require(panel.replace(id, next_version, records).has_value());
    require(panel.select(1));
    require(workspace.close(id, DocumentCloseDecision::discard).has_value());
    require(panel.status() == DocumentDiagnosticsStatus::document_closed);
    require(!panel.target(1) && panel.state().get().visible.empty());
    auto closed = panel.replace(id, next_version, records);
    require(!closed && closed.error().error == DocumentDiagnosticsError::document_not_open);
    require(workspace.reopen(id).has_value());
    require(panel.status() == DocumentDiagnosticsStatus::document_closed);
    require(!panel.target(1));
    require(panel.replace(id, workspace.document(id)->version(), records).has_value());
    require(panel.status() == DocumentDiagnosticsStatus::current);
    require(panel.state().get().visible.size() == 2);
    require(!events.empty());
    bool saw_stale = false;
    bool saw_closed = false;
    for (const auto& event : events) {
        saw_stale |= event.status == DocumentDiagnosticsStatus::stale;
        saw_closed |= event.status == DocumentDiagnosticsStatus::document_closed;
    }
    require(saw_stale && saw_closed);
    subscription.reset();
    const auto count = events.size();
    panel.clear();
    require(panel.status() == DocumentDiagnosticsStatus::empty);
    require(!panel.target(1) && events.size() == count);
}

void test_empty_and_ties() {
    DocumentWorkspace workspace;
    auto opened = workspace.open("ties", "abc");
    require(opened.has_value());
    const auto version = workspace.document(*opened)->version();
    DocumentDiagnostics panel(workspace);
    std::vector<DocumentDiagnosticRecord> records{
        {9, DiagnosticSeverity::info, "", 1, 2, ""},
        {7, DiagnosticSeverity::info, "", 1, 1, ""},
        {3, DiagnosticSeverity::info, "", 1, 2, ""}
    };
    require(panel.replace(*opened, version, records).has_value());
    require(panel.state().get().visible == std::vector<DiagnosticId>({7, 3, 9}));
    require(panel.select(3));
    require(panel.replace(*opened, version, {}).has_value());
    require(panel.status() == DocumentDiagnosticsStatus::current);
    require(panel.state().get().visible.empty() && !panel.selected_target());
}

} // namespace

int main() {
    test_projection_and_navigation();
    test_atomic_validation();
    test_workspace_lifecycle();
    test_empty_and_ties();
}
