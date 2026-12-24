#include <cx/gpui/document_tabs_state.hpp>

#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace cx::gpui;

void check(bool condition) {
    if (!condition) std::abort();
}

DocumentId open_document(DocumentWorkspace& workspace, const std::string& title) {
    const auto result = workspace.open(title, "contents");
    check(result.has_value());
    return *result;
}

void check_order(const DocumentTabsState& tabs, const std::vector<DocumentId>& expected) {
    check(tabs.tabs().size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) check(tabs.tabs()[i].id == expected[i]);
}

void check_error(const std::expected<void, WorkspaceError>& result, WorkspaceError error) {
    check(!result && result.error() == error);
}

void reorder_and_rename() {
    DocumentWorkspace workspace;
    DocumentTabsState tabs(workspace);
    const auto a = open_document(workspace, "A");
    const auto b = open_document(workspace, "B");
    const auto c = open_document(workspace, "C");
    check(a != b && b != c && a != c);
    check(tabs.select(b).has_value());

    const auto* original = workspace.document(a);
    check(original != nullptr);
    const auto version = original->version();
    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot&) { ++notifications; });
    const auto revision = workspace.state().get().revision;

    check(tabs.move_before(c, a).has_value());
    check_order(tabs, {c, a, b});
    check(tabs.active() == b && workspace.active() == b);
    check(notifications == 1 && tabs.snapshot().revision == revision + 1);
    check(tabs.move_before(c, std::nullopt).has_value());
    check_order(tabs, {a, b, c});
    check(notifications == 2);
    check(tabs.move_before(a, c).has_value());
    check_order(tabs, {b, a, c});
    check(notifications == 3);

    check(tabs.move_before(a, a).has_value());
    check(tabs.move_before(a, c).has_value());
    check(tabs.move_before(c, std::nullopt).has_value());
    check(tabs.rename(a, "A").has_value());
    check(notifications == 3);

    check(tabs.rename(a, "Renamed").has_value());
    check(notifications == 4);
    check(tabs.tabs()[1].title == "Renamed");
    check(workspace.state().get().documents[1].title == "Renamed");
    check(workspace.document(a) == original && original->version() == version);
    check(original->text() == "contents" && !workspace.dirty(a));
    check(workspace.active() == b);
    check(tabs.rename(c, "Renamed").has_value());
    check(notifications == 5);
}

void errors_and_reopen() {
    DocumentWorkspace workspace;
    DocumentTabsState tabs(workspace);
    const auto a = open_document(workspace, "A");
    const auto b = open_document(workspace, "B");
    const auto c = open_document(workspace, "C");
    check(tabs.rename(b, "Renamed B").has_value());
    const auto* original = workspace.document(b);
    check(original != nullptr);
    const auto version = original->version();
    check(tabs.request_close(b) == DocumentTabCloseResult::closed);
    check_order(tabs, {a, c});

    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot&) { ++notifications; });
    const auto revision = tabs.snapshot().revision;
    check_error(tabs.move_before(b, a), WorkspaceError::not_open);
    check_error(tabs.move_before(a, b), WorkspaceError::not_open);
    check_error(tabs.rename(b, "Closed"), WorkspaceError::not_open);
    check_error(tabs.move_before(0, a), WorkspaceError::unknown_document);
    check_error(tabs.move_before(a, 0), WorkspaceError::unknown_document);
    check_error(tabs.rename(0, "Unknown"), WorkspaceError::unknown_document);
    check_error(tabs.reopen(0), WorkspaceError::unknown_document);
    check_error(tabs.reopen(a), WorkspaceError::already_open);
    check(notifications == 0 && tabs.snapshot().revision == revision);
    check_order(tabs, {a, c});

    check(tabs.reopen(b).has_value());
    check(notifications == 1);
    check_order(tabs, {a, c, b});
    check(tabs.active() == b && tabs.tabs().back().title == "Renamed B");
    check(workspace.document(b) == original && original->version() == version);
    check(original->text() == "contents");
    check(tabs.move_before(b, a).has_value());
    check_order(tabs, {b, a, c});
    check(tabs.request_close(b) == DocumentTabCloseResult::closed);
    check(tabs.active() == c);
}

} // namespace

int main() {
    reorder_and_rename();
    errors_and_reopen();
}
