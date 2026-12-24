#if __has_include("cx/gpui/document_workspace.hpp")
#include "cx/gpui/document_workspace.hpp"
#elif __has_include("support/cx/gpui/document_workspace.hpp")
#include "support/cx/gpui/document_workspace.hpp"
#else
#include "../support/cx/gpui/document_workspace.hpp"
#endif

#include <iostream>
#include <string>
#include <vector>

namespace {
using namespace cx::gpui;
int failures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "Check failed at line " << line << ": " << expression << '\n';
        ++failures;
    }
}
#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void test_two_documents_and_stale_edits() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "alpha");
    const auto second = workspace.open("second", "beta");
    CHECK(first.has_value());
    CHECK(second.has_value());
    if (!first || !second) return;
    CHECK(*first != *second);
    CHECK(workspace.active() == *second);
    CHECK(workspace.state().get().documents.size() == 2);
    const auto version = workspace.document(*first)->version();
    const std::vector<SourceEdit> edits{{0, 5, "ALPHA"}};
    const auto result = workspace.apply_edits(*first, version, edits);
    CHECK(result.has_value());
    CHECK(workspace.document(*first)->text() == "ALPHA");
    CHECK(workspace.document(*second)->text() == "beta");
    CHECK(workspace.active() == *second);
    CHECK(workspace.dirty(*first));
    CHECK(!workspace.dirty(*second));
    const auto stale = workspace.apply_edits(*first, version, edits);
    CHECK(!stale.has_value());
    if (!stale) CHECK(stale.error().status == DocumentEditStatus::stale_version);
    CHECK(workspace.document(*first)->text() == "ALPHA");
    CHECK(workspace.undo(*first));
    CHECK(!workspace.dirty(*first));
    CHECK(workspace.redo(*first));
    CHECK(workspace.dirty(*first));
    CHECK(!workspace.mark_saved(*first, version).has_value());
    CHECK(workspace.mark_saved(*first, workspace.document(*first)->version()).has_value());
    CHECK(!workspace.dirty(*first));
}

void test_close_reopen_and_notifications() {
    DocumentWorkspace workspace;
    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot&) { ++notifications; });
    const auto first = workspace.open("first", "one");
    const auto second = workspace.open("second", "two");
    CHECK(first.has_value());
    CHECK(second.has_value());
    if (!first || !second) return;
    CHECK(workspace.select(*first).has_value());
    const auto version = workspace.document(*first)->version();
    const std::vector<SourceEdit> edits{{0, 3, "changed"}};
    CHECK(workspace.apply_edits(*first, version, edits).has_value());
    const auto before_close = notifications;
    const auto denied = workspace.close(*first);
    CHECK(!denied.has_value());
    if (!denied) CHECK(denied.error() == WorkspaceError::unsaved_changes);
    CHECK(!workspace.close(*first, DocumentCloseDecision::cancel).has_value());
    CHECK(notifications == before_close);
    CHECK(workspace.close(*first, DocumentCloseDecision::discard).has_value());
    CHECK(workspace.active() == *second);
    CHECK(!workspace.is_open(*first));
    CHECK(!workspace.apply_edits(*first, version, edits).has_value());
    CHECK(workspace.reopen(*first).has_value());
    CHECK(workspace.active() == *first);
    CHECK(workspace.document(*first)->text() == "one");
    CHECK(!workspace.dirty(*first));
    const auto stale = workspace.apply_edits(*first, version, edits);
    CHECK(!stale.has_value());
    if (!stale) CHECK(stale.error().status == DocumentEditStatus::stale_version);
    subscription.reset();
    const auto before_unsubscribe = notifications;
    CHECK(workspace.close(*first).has_value());
    CHECK(notifications == before_unsubscribe);
}

void test_input_and_read_only() {
    DocumentWorkspace workspace(4);
    CHECK(!workspace.open("large", "12345").has_value());
    CHECK(!workspace.open("invalid", std::string(1, static_cast<char>(0xff))).has_value());
    const auto id = workspace.open("valid", "abc");
    CHECK(id.has_value());
    if (!id) return;
    CHECK(workspace.set_read_only(*id, true).has_value());
    const std::vector<SourceEdit> edits{{0, 1, "z"}};
    const auto result = workspace.apply_edits(*id, workspace.document(*id)->version(), edits);
    CHECK(!result.has_value());
    if (!result) CHECK(result.error().status == DocumentEditStatus::read_only);
    CHECK(workspace.document(*id)->text() == "abc");
}
} // namespace

int main() {
    test_two_documents_and_stale_edits();
    test_close_reopen_and_notifications();
    test_input_and_read_only();
    return failures ? 1 : 0;
}
