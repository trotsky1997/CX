#include "../support/cx/gpui/workspace_document_search_element.hpp"

#include <cassert>
#include <string>

using namespace cx::gpui;

int main() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("First", "one two one");
    const auto second = workspace.open("Second", "one three");
    assert(first && second);
    auto found = search_workspace_documents(workspace, "one");
    assert(found);
    WorkspaceDocumentSearchElement element(workspace, *found);
    assert(element.row_count() == 3);
    assert(element.rows().size() == 3);
    assert(!element.row(3));
    const auto row = element.row(0);
    assert(row && row->status == WorkspaceSearchRowStatus::fresh);
    assert(row->title == "First");
    assert(row->match.document_id == *first);
    assert(row->accessibility_label.find("First") != std::string::npos);
    assert(row->accessibility_label.find("bytes 0 to 3") != std::string::npos);
    const auto id = workspace_search_row_id("results", row->match);
    assert(id == workspace_search_row_id("results", row->match));
    assert(id != workspace_search_row_id("results", element.row(1)->match));
    const auto selected = element.select({row->match});
    assert(selected && *selected == row->match);
    assert(workspace.active() == *first);
    assert(element.row(0)->selected);

    auto absent = row->match;
    ++absent.document_version;
    assert(workspace_search_row_id("results", absent) != id);
    const auto rejected = element.select({absent});
    assert(!rejected && rejected.error() == WorkspaceSearchElementError::unknown_result);
    assert(element.selected() == row->match);

    const auto closed = workspace.close(*first);
    assert(closed);
    const auto stale = element.row(0);
    assert(stale && stale->status == WorkspaceSearchRowStatus::stale);
    assert(stale->reason == SelectionStaleReason::document_closed);
    assert(stale->accessibility_label.find("document closed") != std::string::npos);
    const auto stale_action = element.select({row->match});
    assert(!stale_action && stale_action.error() == WorkspaceSearchElementError::stale_result);
    assert(workspace.active() == *second);
    element.clear_selection();
    assert(!element.selected());

    found->truncated = true;
    assert(element.accessibility_label().find("truncated") != std::string::npos);
    found->flat_matches.clear();
    assert(element.row_count() == 0 && element.rows().empty());
    const auto removed = element.select({row->match});
    assert(!removed && removed.error() == WorkspaceSearchElementError::unknown_result);

    WorkspaceDocumentSearch search(workspace);
    DocumentWorkspace other;
    WorkspaceDocumentSearchElement mismatched(other, search);
    const auto mismatch = mismatched.select({row->match});
    assert(!mismatch && mismatch.error() == WorkspaceSearchElementError::workspace_mismatch);
}
