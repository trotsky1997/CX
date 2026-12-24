#include <cx/gpui/document_search_navigation.hpp>

#include <stdexcept>
#include <string>

namespace cx::gpui::tests {
namespace {

void require_navigation(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

DocumentId open_navigation_document(DocumentWorkspace& workspace,
                                    const std::string& title, const std::string& text) {
    const auto result = workspace.open(title, text);
    if (!result) throw std::runtime_error("opening document failed");
    return *result;
}

WorkspaceSearchResult search_navigation_documents(const DocumentWorkspace& workspace) {
    auto result = search_workspace_documents(workspace, "cat");
    if (!result) throw std::runtime_error("workspace search failed");
    return std::move(*result);
}

} // namespace

// Source-only test entry for the project's test runner.
void test_document_search_navigation() {
    DocumentWorkspace workspace;
    const auto first = open_navigation_document(workspace, "first", "cat cat");
    const auto second = open_navigation_document(workspace, "second", "a cat");
    const auto results = search_navigation_documents(workspace);
    require_navigation(results.flat_matches.size() == 3, "expected three matches");

    DocumentSearchNavigation navigation(workspace, results);
    require_navigation(!navigation.active_match(), "initial selection must be empty");
    require_navigation(navigation.next() == results.flat_matches[0], "next starts at first");
    require_navigation(navigation.next() == results.flat_matches[1], "next advances");
    require_navigation(navigation.previous() == results.flat_matches[0], "previous retreats");
    require_navigation(navigation.previous() == results.flat_matches[2], "previous wraps");
    require_navigation(navigation.next() == results.flat_matches[0], "next wraps");
    const auto selected = navigation.select_document(first, 1);
    require_navigation(selected && selected->document_id == first && selected->range.begin == 4,
                       "select document occurrence");
    require_navigation(!navigation.select_document(second, 1), "missing occurrence rejected");
    require_navigation(navigation.active_match() == selected, "failed selection preserves cursor");
    require_navigation(!navigation.select_match(3), "out of range index rejected");

    navigation.clear_selection();
    require_navigation(navigation.previous() == results.flat_matches.back(), "previous starts at end");
    const auto closed = workspace.close(second);
    require_navigation(closed.has_value(), "close clean document");
    require_navigation(!navigation.active_match(), "closed document invalidates selection");
    require_navigation(!navigation.select_document(second), "closed document cannot be selected");
    const auto after_close = navigation.next();
    require_navigation(after_close && after_close->document_id == first, "navigation skips closed matches");

    // A result with an obsolete version must be rejected even if its text
    // still matches and its document remains open.
    auto stale = results;
    for (auto& match : stale.flat_matches) {
        if (match.document_id == first) ++match.document_version;
    }
    navigation.set_results(std::move(stale));
    require_navigation(!navigation.active_index(), "replacement clears selection");
    require_navigation(!navigation.select_document(first), "version mismatch rejected");
    require_navigation(!navigation.next() && !navigation.previous(), "all stale matches skipped");

    const auto reopened = workspace.reopen(second);
    require_navigation(reopened.has_value(), "reopen document");
    navigation.set_results(search_navigation_documents(workspace));
    const auto second_match = navigation.select_document(second);
    require_navigation(second_match && second_match->document_id == second, "select reopened document");
    navigation.clear();
    require_navigation(navigation.results().flat_matches.empty() && !navigation.next() &&
                       !navigation.previous() && !navigation.active_match(), "clear removes results");
}

} // namespace cx::gpui::tests

int main() { cx::gpui::tests::test_document_search_navigation(); }
