#include "cx/gpui/document_tabs_state.hpp"

#include <cassert>
#include <string>

using namespace cx::gpui;

int main() {
    DocumentWorkspace workspace;
    DocumentTabsState tabs(workspace);

    auto first_result = workspace.open("first.txt", "alpha");
    assert(first_result);
    const auto first = *first_result;
    assert(tabs.tabs().size() == 1);
    assert(tabs.tabs().front().id == first);
    assert(tabs.active() == first);

    auto second_result = workspace.open("second.txt", "beta");
    assert(second_result);
    const auto second = *second_result;
    assert(tabs.active() == second);
    assert(tabs.tabs().size() == 2);

    const SourceEdit edit{0, 0, "changed "};
    auto changed = workspace.apply_edits(first, workspace.document(first)->version(),
                                         std::span<const SourceEdit>(&edit, 1));
    assert(changed);
    assert(tabs.tabs().front().id == first);
    assert(tabs.tabs().front().dirty);
    assert(tabs.tabs().front().title == "first.txt*");
    assert(workspace.document(first)->text() == "changed alpha");

    assert(tabs.select(first));
    assert(workspace.active() == first);
    assert(workspace.document(first)->text() == "changed alpha");

    assert(tabs.request_close(first) == DocumentTabCloseResult::confirmation_required);
    assert(tabs.close_confirmation() == first);
    assert(workspace.is_open(first));
    assert(tabs.confirm_close(DocumentCloseDecision::cancel) == DocumentTabCloseResult::cancelled);
    assert(!tabs.close_confirmation());
    assert(workspace.is_open(first));

    assert(tabs.request_close(first) == DocumentTabCloseResult::confirmation_required);
    assert(tabs.confirm_close(DocumentCloseDecision::discard) == DocumentTabCloseResult::closed);
    assert(!workspace.is_open(first));
    assert(workspace.document(first)->text() == "alpha");
    assert(tabs.tabs().size() == 1);
    assert(tabs.tabs().front().id == second);

    assert(tabs.select(first).error() == WorkspaceError::not_open);
    assert(workspace.reopen(first));
    assert(tabs.tabs().size() == 2);
    assert(tabs.tabs().back().id == first);
    assert(tabs.active() == first);
    assert(workspace.document(first)->text() == "alpha");

    assert(tabs.request_close(second) == DocumentTabCloseResult::closed);
    assert(!workspace.is_open(second));
    return 0;
}
