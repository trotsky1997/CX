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

void test_commit_and_undo() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "alpha");
    const auto second = workspace.open("second", "beta");
    CHECK(first && second);
    if (!first || !second) return;

    const auto* first_doc = workspace.document(*first);
    const auto* second_doc = workspace.document(*second);
    const auto first_version = first_doc->version();
    const auto second_version = second_doc->version();
    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot& snapshot) {
        ++notifications;
        CHECK(snapshot.documents.size() == 2);
        CHECK(first_doc->text() == "ALPHA");
        CHECK(second_doc->text() == "BETA");
    });

    const std::vector<WorkspaceDocumentEdit> edits{
        {*first, first_version, {{0, 5, "ALPHA"}}, {}},
        {*second, second_version, {{0, 4, "BETA"}}, {}}
    };
    const auto result = workspace.apply_workspace_edits(edits);
    CHECK(result.has_value());
    if (!result) return;
    CHECK(result->changed);
    CHECK(result->results.size() == 2);
    if (result->results.size() == 2) {
        CHECK(result->results[0].first == *first);
        CHECK(result->results[1].first == *second);
        CHECK(result->results[0].second.previous_version == first_version);
        CHECK(result->results[1].second.previous_version == second_version);
        CHECK(result->results[0].second.new_version == first_doc->version());
        CHECK(result->results[1].second.new_version == second_doc->version());
    }
    CHECK(workspace.document(*first) == first_doc);
    CHECK(workspace.document(*second) == second_doc);
    CHECK(first_doc->text() == "ALPHA");
    CHECK(second_doc->text() == "BETA");
    CHECK(workspace.dirty(*first) && workspace.dirty(*second));
    CHECK(notifications == 1);
    subscription.reset();

    CHECK(workspace.undo(*first));
    CHECK(first_doc->text() == "alpha");
    CHECK(second_doc->text() == "BETA");
    CHECK(!workspace.dirty(*first));
    CHECK(workspace.undo(*second));
    CHECK(second_doc->text() == "beta");
    CHECK(!workspace.dirty(*second));
    CHECK(workspace.redo(*first));
    CHECK(workspace.redo(*second));
    CHECK(first_doc->text() == "ALPHA");
    CHECK(second_doc->text() == "BETA");
}

void test_stale_rollback_preserves_history() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "one");
    const auto second = workspace.open("second", "two");
    CHECK(first && second);
    if (!first || !second) return;
    const auto* a = workspace.document(*first);
    const auto* b = workspace.document(*second);
    const std::vector<SourceEdit> initial{{0, 3, "ONE"}};
    CHECK(workspace.apply_edits(*first, a->version(), initial).has_value());
    const auto av = a->version();
    const auto bv = b->version();
    const auto anchor = a->anchor();
    const auto caret = a->caret();
    const auto revision = workspace.state().get().revision;
    std::size_t notifications = 0;
    auto subscription = workspace.subscribe([&](const DocumentWorkspaceSnapshot&) { ++notifications; });

    const std::vector<WorkspaceDocumentEdit> edits{
        {*first, av, {{0, 3, "changed"}}, {}},
        {*second, bv + 1, {{0, 3, "changed"}}, {}}
    };
    const auto result = workspace.apply_workspace_edits(edits);
    CHECK(!result);
    if (!result) {
        CHECK(result.error().id == *second);
        CHECK(result.error().error.status == DocumentEditStatus::stale_version);
        CHECK(result.error().error.actual_version == bv);
    }
    CHECK(a->text() == "ONE" && b->text() == "two");
    CHECK(a->version() == av && b->version() == bv);
    CHECK(a->anchor() == anchor && a->caret() == caret);
    CHECK(workspace.state().get().revision == revision);
    CHECK(notifications == 0);
    subscription.reset();
    CHECK(workspace.undo(*first));
    CHECK(a->text() == "one");
    CHECK(!workspace.undo(*second));
    CHECK(workspace.redo(*first));
    CHECK(a->text() == "ONE");
}

void test_rejections_and_noops() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "abc");
    const auto second = workspace.open("second", "def");
    CHECK(first && second);
    if (!first || !second) return;
    const auto* a = workspace.document(*first);
    const auto* b = workspace.document(*second);
    const auto av = a->version();
    const auto bv = b->version();
    const auto revision = workspace.state().get().revision;
    const std::vector<WorkspaceDocumentEdit> duplicate{
        {*first, av, {{0, 1, "A"}}, {}},
        {*first, av, {}, {}}
    };
    const auto repeated = workspace.apply_workspace_edits(duplicate);
    CHECK(!repeated);
    if (!repeated) CHECK(repeated.error().id == *first);
    const auto empty = workspace.apply_workspace_edits({});
    CHECK(empty && !empty->changed && empty->results.empty());
    const std::vector<WorkspaceDocumentEdit> no_edits{{*first, av, {}, {}}};
    const auto unchanged = workspace.apply_workspace_edits(no_edits);
    CHECK(unchanged && !unchanged->changed && unchanged->results.size() == 1);
    const std::vector<WorkspaceDocumentEdit> unknown{{0, 0, {}, {}}};
    const auto missing = workspace.apply_workspace_edits(unknown);
    CHECK(!missing);
    if (!missing) CHECK(missing.error().id == 0);
    CHECK(workspace.state().get().revision == revision);
    CHECK(a->text() == "abc" && a->version() == av);

    CHECK(workspace.set_read_only(*second, true).has_value());
    const std::vector<WorkspaceDocumentEdit> read_only{
        {*first, av, {{0, 1, "A"}}, {}},
        {*second, bv, {{0, 1, "D"}}, {}}
    };
    const auto denied = workspace.apply_workspace_edits(read_only);
    CHECK(!denied);
    if (!denied) {
        CHECK(denied.error().id == *second);
        CHECK(denied.error().error.status == DocumentEditStatus::read_only);
    }
    CHECK(a->text() == "abc" && b->text() == "def");
    CHECK(workspace.close(*second).has_value());
    const std::vector<WorkspaceDocumentEdit> closed{{*second, bv, {}, {}}};
    const auto closed_result = workspace.apply_workspace_edits(closed);
    CHECK(!closed_result);
    if (!closed_result) CHECK(closed_result.error().id == *second);
}

void test_invalid_utf8_and_ranges() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "abc");
    const auto second = workspace.open("second", "\xc3\xa9x");
    CHECK(first && second);
    if (!first || !second) return;
    const auto* a = workspace.document(*first);
    const auto* b = workspace.document(*second);
    const auto av = a->version();
    const auto bv = b->version();
    const auto revision = workspace.state().get().revision;
    std::vector<WorkspaceDocumentEdit> edits{
        {*first, av, {{0, 1, "A"}}, {}},
        {*second, bv, {{1, 2, "e"}}, {}}
    };
    const auto boundary = workspace.apply_workspace_edits(edits);
    CHECK(!boundary);
    if (!boundary) {
        CHECK(boundary.error().id == *second);
        CHECK(boundary.error().error.status == DocumentEditStatus::invalid_boundary);
    }
    edits[1].edits = {{0, 2, std::string(1, static_cast<char>(0xff))}};
    const auto invalid = workspace.apply_workspace_edits(edits);
    CHECK(!invalid);
    if (!invalid) CHECK(invalid.error().error.status == DocumentEditStatus::invalid_utf8);
    CHECK(a->text() == "abc" && b->text() == "\xc3\xa9x");
    CHECK(a->version() == av && b->version() == bv);
    CHECK(workspace.state().get().revision == revision);
}
} // namespace

int main() {
    test_commit_and_undo();
    test_stale_rollback_preserves_history();
    test_rejections_and_noops();
    test_invalid_utf8_and_ranges();
    return failures ? 1 : 0;
}
