#include "../support/cx/gpui/tree_model.hpp"

#include <cassert>
#include <string>
#include <vector>

using cx::gpui::TreeModel;
using cx::gpui::TreeNavigation;
using cx::gpui::TreeNodeId;

static std::vector<TreeNodeId> visible_ids(const TreeModel& tree) {
    std::vector<TreeNodeId> ids;
    for (const auto& row : tree.visible_rows()) ids.push_back(row.id);
    return ids;
}

int main() {
    TreeModel tree(6);
    assert(!tree.add(1, 9, "missing parent"));
    assert(tree.add(1, 0, "root"));
    assert(!tree.add(1, 0, "duplicate"));
    assert(!tree.add(0, 1, "reserved id"));
    assert(tree.add(10, 1, "alpha"));
    assert(tree.add(20, 1, "beta"));
    assert(tree.add(11, 10, "leaf"));
    assert(tree.add(12, 10, "leaf two"));
    assert(tree.add(21, 20, "other leaf"));
    assert(!tree.add(30, 1, "over capacity"));

    auto rows = tree.visible_rows();
    assert(rows.size() == 6);
    assert(rows[0].id == 1 && rows[0].depth == 0 && rows[0].has_children);
    assert(rows[2].id == 11 && rows[2].depth == 2);

    assert(tree.collapse(10));
    rows = tree.visible_rows();
    assert(rows.size() == 4 && rows[1].id == 10 && !rows[1].expanded);
    assert(!tree.select(11));
    assert(tree.select(10));
    assert(tree.navigate(TreeNavigation::right));
    assert(tree.selection() == 10);
    assert(tree.navigate(TreeNavigation::right));
    assert(tree.selection() == 11);
    assert(tree.navigate(TreeNavigation::down));
    assert(tree.selection() == 12);
    assert(tree.navigate(TreeNavigation::left));
    assert(tree.selection() == 10);
    assert(tree.navigate(TreeNavigation::end));
    assert(tree.selection() == 21);
    assert(!tree.navigate(TreeNavigation::down));

    assert(tree.remove(10));
    assert(!tree.contains(11) && !tree.contains(12));
    assert(tree.size() == 3);
    assert(!tree.remove(10));
    assert(tree.selection() == 21);
    assert(tree.remove(1));
    assert(tree.size() == 0 && !tree.selection());
    assert(tree.add(99, 0, "new root"));
    assert(tree.visible_rows().front().id == 99);

    TreeModel empty(0);
    assert(!empty.add(1, 0, "cannot fit"));
    assert(!empty.navigate(TreeNavigation::home));

    TreeModel moves;
    assert(moves.add(1, 0, "root"));
    assert(moves.add(2, 1, "alpha"));
    assert(moves.add(3, 1, "beta"));
    assert(moves.add(4, 2, "branch"));
    assert(moves.add(5, 4, "leaf"));
    assert(moves.add(6, 3, "first"));
    assert(moves.add(7, 3, "last"));
    assert(moves.select(5));
    assert(moves.move_subtree(4, 3, 1));
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2, 3, 6, 4, 5, 7}));
    assert(moves.size() == 7 && moves.selection() == 5);
    rows = moves.visible_rows();
    assert(rows[4].text == "branch" && rows[4].depth == 2 && rows[4].expanded && rows[4].has_children);
    assert(rows[5].text == "leaf" && rows[5].depth == 3);

    // Positions refer to the remaining siblings, including the end position.
    assert(moves.move_subtree(6, 3, 2));
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2, 3, 4, 5, 7, 6}));
    assert(moves.move_subtree(6, 3, 0));
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2, 3, 6, 4, 5, 7}));
    assert(moves.move_subtree(4, 3, 1));
    assert(moves.selection() == 5);

    const auto before = visible_ids(moves);
    assert(!moves.move_subtree(1, 3, 0));
    assert(!moves.move_subtree(4, 4, 0));
    assert(!moves.move_subtree(3, 5, 0));
    assert(!moves.move_subtree(4, 2, 1));
    assert(!moves.move_subtree(6, 3, 3));
    assert(!moves.move_subtree(99, 3, 0));
    assert(!moves.move_subtree(4, 99, 0));
    assert(visible_ids(moves) == before && moves.selection() == 5 && moves.size() == 7);

    // The destination is itself hidden beneath a collapsed ancestor.
    assert(moves.collapse(2));
    assert(moves.add(8, 2, "hidden destination"));
    assert(moves.move_subtree(4, 8, 0));
    assert(moves.selection() == 2);
    assert(!moves.select(5));
    assert(moves.expand(2));
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2, 8, 4, 5, 3, 6, 7}));
    assert(moves.select(5));

    // Moving a collapsed subtree preserves its expansion state.
    assert(moves.collapse(4));
    assert(moves.selection() == 4);
    assert(moves.move_subtree(4, 3, 0));
    rows = moves.visible_rows();
    assert(rows[4].id == 4 && !rows[4].expanded && rows[4].has_children);
    assert(moves.selection() == 4);
    assert(moves.expand(4));
    assert(moves.select(5));

    // Removing a nested branch erases several earlier vector entries after moves.
    assert(moves.remove(3));
    assert(!moves.contains(3) && !moves.contains(4) && !moves.contains(5));
    assert(!moves.contains(6) && !moves.contains(7));
    assert(moves.selection() == std::nullopt);
    assert(moves.size() == 3);
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2, 8}));
    assert(moves.add(9, 8, "new leaf"));
    assert(moves.remove(8));
    assert(!moves.contains(9));
    assert((visible_ids(moves) == std::vector<TreeNodeId>{1, 2}));
}
