#include "../support/cx/gpui/tree_view_element.hpp"
#include "../support/cx/gpui/element_tree.hpp"

#include <cassert>
#include <memory>
#include <vector>

using namespace cx::gpui;

static void test_move_subtree_actions() {
    auto model = std::make_shared<TreeModel>();
    assert(model->add(1, 0, "Root"));
    assert(model->add(2, 1, "First"));
    assert(model->add(3, 1, "Second"));
    assert(model->add(4, 1, "Destination"));
    assert(model->add(5, 2, "Child"));
    assert(model->collapse(4));
    assert(model->select(5));
    auto state = std::make_shared<TreeViewState>(model);
    std::vector<TreeSelectionChanged> changes;
    int repaints = 0;
    state->on_selection_changed([&](const TreeSelectionChanged& change, EventContext&) {
        changes.push_back(change);
    });
    state->on_repaint([&] { ++repaints; });
    ElementTree tree(tree_view_element("files", state));
    tree.arrange({0, 0, 240, 48});
    assert(tree.focus("files"));
    Scene scene;
    std::string error;
    assert(tree.paint(scene, error));

    const auto rows_are = [&](std::vector<TreeNodeId> expected) {
        std::vector<TreeNodeId> actual;
        for (const auto& row : model->visible_rows()) actual.push_back(row.id);
        return actual == expected;
    };
    const auto move = [&](TreeNodeId source, TreeNodeId parent, std::size_t position) {
        return tree.dispatch_action(Action::of(TreeMoveSubtree{source, parent, position}));
    };

    // Positions refer to the destination's children after removal.
    assert(move(2, 1, 2).handled);
    assert(rows_are({1, 3, 4, 2, 5}));
    assert(model->selection() == 5);
    assert(changes.empty() && repaints == 1);
    assert(state->view().scroll_offset() > 0.0F);
    assert(state->view().hit_test({45, 36}) == 5);

    // Moving the selected subtree under a collapsed parent selects that parent.
    assert(move(2, 4, 0).handled);
    assert(rows_are({1, 3, 4}));
    assert(model->selection() == 4);
    assert(changes.size() == 1 && changes[0].previous == 5 && changes[0].selected == 4);
    assert(repaints == 2);
    assert(state->view().hit_test({45, 36}) == 4);

    // A cycle and invalid position must propagate without changing the view.
    const auto offset = state->view().scroll_offset();
    int propagated = 0;
    tree.on_global_action(std::string(TreeMoveSubtree::action_name), [&](const Action&, EventContext& context) {
        ++propagated;
        context.propagate();
    });
    assert(!move(4, 5, 0).handled);
    assert(!move(1, 3, 0).handled);
    assert(!move(3, 1, 99).handled);
    assert(propagated == 3);
    assert(rows_are({1, 3, 4}));
    assert(model->selection() == 4 && changes.size() == 1 && repaints == 2);
    assert(state->view().scroll_offset() == offset);
    assert(model->expand(4));
    assert(rows_are({1, 3, 4, 2, 5}));

    // A move into a collapsed branch does not notify when selection stays put.
    assert(model->collapse(4));
    assert(move(3, 4, 1).handled);
    assert(model->selection() == 4 && changes.size() == 1 && repaints == 3);
    assert(rows_are({1, 4}));
}

int main() {
    auto model = std::make_shared<TreeModel>();
    assert(model->add(1, 0, "Root"));
    assert(model->add(2, 1, "First"));
    assert(model->add(3, 1, "Second"));
    auto state = std::make_shared<TreeViewState>(model);
    std::vector<TreeSelectionChanged> changes;
    int repaints = 0;
    state->on_selection_changed([&](const TreeSelectionChanged& change, EventContext&) {
        changes.push_back(change);
    });
    state->on_repaint([&] { ++repaints; });

    ElementTree tree(tree_view_element("files", state));
    tree.arrange({0, 0, 240, 72});
    Scene scene;
    std::string error;
    assert(tree.paint(scene, error));
    assert(scene.complete());

    auto click = [&](Point position) {
        (void)tree.dispatch(InputEvent{PointerEvent{PointerEvent::Kind::down, position, MouseButton::left}});
        (void)tree.dispatch(InputEvent{PointerEvent{PointerEvent::Kind::up, position, MouseButton::left}});
    };
    auto key = [&](Key value) {
        return tree.dispatch(InputEvent{KeyEvent{value, true, 0, false}});
    };
    click({45, 30});
    assert(tree.focused_id() == "files");
    assert(model->selection() == 2);
    assert(changes.size() == 1 && !changes[0].previous && changes[0].selected == 2);
    click({45, 30});
    assert(changes.size() == 1);
    assert(key(Key::down).default_prevented);
    assert(model->selection() == 3 && changes.size() == 2);
    assert(key(Key::home).handled);
    assert(model->selection() == 1 && changes.size() == 3);
    assert(key(Key::left).handled);
    assert(model->visible_rows().size() == 1 && changes.size() == 3);
    assert(key(Key::right).handled);
    assert(model->visible_rows().size() == 3 && changes.size() == 3);
    assert(key(Key::right).handled);
    assert(model->selection() == 2 && changes.size() == 4);
    click({5, 10});
    assert(model->selection() == 1 && changes.size() == 5);
    assert(changes.back().previous == 2 && changes.back().selected == 1);
    assert(repaints > 0);
    Scene collapsed;
    assert(tree.paint(collapsed, error) && collapsed.complete());

    // A rebuilt tree shares the same model and view, and restores keyed focus.
    const auto interaction = tree.interaction();
    ElementTree rebuilt(tree_view_element("files", state));
    rebuilt.arrange({0, 0, 240, 48});
    rebuilt.restore_interaction(interaction);
    assert(rebuilt.focused_id() == "files");
    Scene resized;
    assert(rebuilt.paint(resized, error) && resized.complete());
    (void)rebuilt.dispatch(InputEvent{KeyEvent{Key::right, true, 0, false}});
    (void)rebuilt.dispatch(InputEvent{KeyEvent{Key::end, true, 0, false}});
    assert(model->selection() == 3);
    assert(state->view().scroll_offset() > 0.0F);
    Scene scrolled;
    assert(rebuilt.paint(scrolled, error) && scrolled.complete());
    const auto offset = state->view().scroll_offset();
    (void)rebuilt.dispatch(InputEvent{PointerEvent{PointerEvent::Kind::wheel, {20, 20}, MouseButton::none, 0, -24}});
    assert(state->view().scroll_offset() < offset);
    Scene after_wheel;
    assert(rebuilt.paint(after_wheel, error) && after_wheel.complete());
    assert(state->view().scroll_offset() < offset);

    // The elements retain the shared state and its model.
    std::weak_ptr<TreeModel> lifetime = model;
    model.reset();
    state.reset();
    assert(!lifetime.expired());

    test_move_subtree_actions();
}
