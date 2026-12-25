// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/accessibility.hpp>
#include <cx/gpui/accessibility_actions.hpp>
#include <cx/gpui/element_accessibility.hpp>
#include <cx/gpui/element_tree.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace {

using cx::gpui::AccessibilityActivate;
using cx::gpui::AccessibilityAction;
using cx::gpui::AccessibilityActionError;
using cx::gpui::AccessibilityActionErrorCode;
using cx::gpui::AccessibilityActionResult;
using cx::gpui::AccessibilityFocus;
using cx::gpui::AccessibilityNode;
using cx::gpui::AccessibilityRole;
using cx::gpui::AccessibilityTree;
using cx::gpui::AccessibilityValueChange;
using cx::gpui::Action;
using cx::gpui::Element;
using cx::gpui::ElementAccessibilityActionFactory;
using cx::gpui::ElementAccessibilityMetadata;
using cx::gpui::ElementAccessibilityMetadataLookup;
using cx::gpui::ElementAccessibilitySnapshot;
using cx::gpui::ElementTree;
using cx::gpui::InputEvent;
using cx::gpui::Key;
using cx::gpui::KeyEvent;
using cx::gpui::Rect;

void expect_ok(const AccessibilityActionResult& result) {
    CX_REQUIRE(std::holds_alternative<std::monostate>(result));
}

void expect_error(const AccessibilityActionResult& result,
                  AccessibilityActionErrorCode expected_code,
                  std::uint64_t expected_node_id) {
    const auto* err = std::get_if<AccessibilityActionError>(&result);
    CX_REQUIRE(err != nullptr);
    CX_CHECK(err->code == expected_code);
    CX_CHECK(err->node_id == expected_node_id);
    std::cout << "rejected:" << err->node_id << ";";
}

ElementAccessibilityMetadataLookup make_lookup(
    std::unordered_map<std::string, ElementAccessibilityMetadata> table) {
    return [table = std::move(table)](
               const Element& element) -> std::optional<ElementAccessibilityMetadata> {
        const auto it = table.find(element.id());
        if (it == table.end()) return std::nullopt;
        return it->second;
    };
}

template <class Fn>
bool throws_invalid_argument(Fn&& fn) {
    try {
        fn();
    } catch (const std::invalid_argument&) {
        std::cout << "invalid;";
        return true;
    }
    return false;
}

CX_TEST("gpui_accessibility", "tree_invariants_queries_and_rollback") {
    AccessibilityTree tree;
    const std::vector<AccessibilityNode> valid_nodes{
        {1, 0, AccessibilityRole::Window, Rect{0, 0, 800, 600}, "Main", "", true, false},
        {2, 1, AccessibilityRole::Group, Rect{10, 10, 300, 200}, "Panel", "", true, false},
        {3, 2, AccessibilityRole::Button, Rect{20, 20, 120, 40}, "Save", "", true, true},
        {4, 2, AccessibilityRole::Button, Rect{20, 70, 120, 40}, "Disabled", "", false, false},
    };
    CX_REQUIRE(tree.replace(valid_nodes));
    CX_CHECK(tree.size() == 4);
    CX_REQUIRE(tree.root() != nullptr);
    CX_CHECK(tree.root()->id == 1);
    CX_CHECK(tree.lookup(3) == tree.find(3));
    CX_REQUIRE(tree.focused() != nullptr);
    CX_CHECK(tree.focused()->id == 3);
    CX_CHECK(tree.focus() == tree.focused());

    const auto panel_children = tree.children(2);
    CX_REQUIRE(panel_children.size() == 2);
    CX_CHECK(panel_children[0]->id == 3);
    CX_CHECK(panel_children[1]->id == 4);

    const auto ordered = tree.ordered();
    CX_REQUIRE(ordered.size() == 4);
    CX_CHECK(ordered[0]->id == 1);
    CX_CHECK(ordered[1]->id == 2);
    CX_CHECK(ordered[2]->id == 3);
    CX_CHECK(ordered[3]->id == 4);

    // Hit testing returns the deepest enabled node and skips disabled nodes.
    const auto* hit_button = tree.hit_test(50, 35);
    CX_REQUIRE(hit_button != nullptr);
    CX_CHECK(hit_button->id == 3);
    const auto* hit_over_disabled = tree.hit_test(50, 85);
    CX_REQUIRE(hit_over_disabled != nullptr);
    CX_CHECK(hit_over_disabled->id == 2);
    CX_CHECK(tree.hit_test(900, 900) == nullptr);

    // Invalid replacements must fail and preserve the prior valid tree.
    const std::vector<AccessibilityNode> non_window_root{
        {1, 0, AccessibilityRole::Group, Rect{0, 0, 100, 100}, "BadRoot"},
    };
    CX_CHECK(!tree.replace(non_window_root));

    const std::vector<AccessibilityNode> focused_disabled{
        {1, 0, AccessibilityRole::Window, Rect{0, 0, 100, 100}, "Win"},
        {2, 1, AccessibilityRole::Button, Rect{0, 0, 50, 20}, "Btn", "", false, true},
    };
    CX_CHECK(!tree.replace(focused_disabled));

    const std::vector<AccessibilityNode> multiple_focused{
        {1, 0, AccessibilityRole::Window, Rect{0, 0, 100, 100}, "Win"},
        {2, 1, AccessibilityRole::Button, Rect{0, 0, 50, 20}, "A", "", true, true},
        {3, 1, AccessibilityRole::Button, Rect{0, 20, 50, 20}, "B", "", true, true},
    };
    CX_CHECK(!tree.replace(multiple_focused));

    const std::vector<AccessibilityNode> detached_cycle{
        {1, 0, AccessibilityRole::Window, Rect{0, 0, 100, 100}, "Win"},
        {2, 3, AccessibilityRole::Group, Rect{0, 0, 50, 20}, "CycleA"},
        {3, 2, AccessibilityRole::Group, Rect{0, 0, 50, 20}, "CycleB"},
    };
    CX_CHECK(!tree.replace(detached_cycle));

    CX_CHECK(tree.size() == 4);
    CX_REQUIRE(tree.focused() != nullptr);
    CX_CHECK(tree.focused()->id == 3);
    std::cout << "rollback:" << tree.size() << ":" << tree.focused()->id
              << ";hits:" << tree.hit_test(50, 35)->id << "," << tree.hit_test(50, 85)->id << ";";
}

CX_TEST("gpui_accessibility", "builds_element_tree_snapshot_with_roles_and_pruning") {
    Element root = cx::gpui::div()
        .id("window-root")
        .child(cx::gpui::div()
            .id("toolbar")
            .child(Element::text("Settings").id("title-text"))
            .child(cx::gpui::div().id("save-btn").focusable(true))
            .child(cx::gpui::div().id("auto-save").focusable(true)))
        .child(cx::gpui::div()
            .id("disabled-panel")
            .enabled(false)
            .child(cx::gpui::div().id("locked-btn").focusable(true)))
        .child(cx::gpui::div()
            .id("hidden-panel")
            .visible(false)
            .child(Element::text("Hidden").id("hidden-text")));

    ElementTree elements(std::move(root));
    elements.arrange(Rect{0, 0, 800, 600});

    const auto lookup = make_lookup({
        {"window-root", {1, AccessibilityRole::Group, "Workspace", "", false}},
        {"toolbar", {2, AccessibilityRole::Group, "Toolbar", "", false}},
        {"title-text", {3, std::nullopt, "", "", false}},
        {"save-btn", {4, AccessibilityRole::Button, "Save", "", true, false, "doc.save"}},
        {"auto-save", {5, AccessibilityRole::Checkbox, "Auto-save", "on", true, true}},
        {"disabled-panel", {6, AccessibilityRole::Group, "Locked", "", false}},
        {"locked-btn", {7, AccessibilityRole::Button, "Unlock", "", true}},
        {"hidden-panel", {8, AccessibilityRole::Group, "Hidden", "", false}},
        {"hidden-text", {9, std::nullopt, "", "", false}},
    });

    const ElementAccessibilitySnapshot snapshot =
        build_element_accessibility(elements, lookup);

    // Root always becomes AccessibilityRole::Window regardless of metadata role.
    CX_REQUIRE(snapshot.tree.root() != nullptr);
    CX_CHECK(snapshot.tree.root()->id == 1);
    CX_CHECK(snapshot.tree.root()->role == AccessibilityRole::Window);

    const auto* title = snapshot.tree.find(3);
    CX_REQUIRE(title != nullptr);
    CX_CHECK(title->role == AccessibilityRole::Label);
    CX_CHECK(title->label == "Settings");

    const auto* checkbox = snapshot.tree.find(5);
    CX_REQUIRE(checkbox != nullptr);
    CX_CHECK(checkbox->role == AccessibilityRole::Checkbox);
    CX_CHECK(checkbox->checked);
    CX_CHECK(checkbox->value == "on");

    // Disabled state propagates from parent container to descendants.
    const auto* locked = snapshot.tree.find(7);
    CX_REQUIRE(locked != nullptr);
    CX_CHECK(!locked->enabled);
    CX_CHECK(!locked->focused);

    // Invisible subtrees are omitted from both tree and route map.
    CX_CHECK(snapshot.tree.find(8) == nullptr);
    CX_CHECK(snapshot.tree.find(9) == nullptr);
    CX_CHECK(snapshot.routes.find(8) == snapshot.routes.end());
    CX_CHECK(snapshot.routes.find(9) == snapshot.routes.end());
    std::cout << "snapshot:" << snapshot.tree.size() << ":" << snapshot.routes.size()
              << ";label:" << title->label << ";checked:" << checkbox->checked
              << ";locked:" << locked->enabled << ";";
}

CX_TEST("gpui_accessibility", "rejects_invalid_element_accessibility_metadata") {
    {
        ElementTree missing_role_tree(
            cx::gpui::div().id("win").child(cx::gpui::div().id("unnamed-container")));
        missing_role_tree.arrange(Rect{0, 0, 400, 300});
        const auto lookup = make_lookup({
            {"win", {1, AccessibilityRole::Window}},
            {"unnamed-container", {2, std::nullopt}},
        });
        CX_CHECK(throws_invalid_argument([&] {
            (void)build_element_accessibility(missing_role_tree, lookup);
        }));
    }

    {
        ElementTree duplicate_id_tree(
            cx::gpui::div()
                .id("win")
                .child(Element::text("A").id("t1"))
                .child(Element::text("B").id("t2")));
        duplicate_id_tree.arrange(Rect{0, 0, 400, 300});
        const auto lookup = make_lookup({
            {"win", {1, AccessibilityRole::Window}},
            {"t1", {2, AccessibilityRole::Label}},
            {"t2", {2, AccessibilityRole::Label}},
        });
        CX_CHECK(throws_invalid_argument([&] {
            (void)build_element_accessibility(duplicate_id_tree, lookup);
        }));
    }

    {
        ElementTree missing_element_id_tree(
            cx::gpui::div().id("win").child(Element::text("Anon")));
        missing_element_id_tree.arrange(Rect{0, 0, 400, 300});
        const auto lookup = make_lookup({
            {"win", {1, AccessibilityRole::Window}},
        });
        CX_CHECK(throws_invalid_argument([&] {
            (void)build_element_accessibility(missing_element_id_tree, lookup);
        }));
    }

    {
        ElementTree valid_tree(cx::gpui::div().id("win"));
        valid_tree.arrange(Rect{0, 0, 400, 300});
        CX_CHECK(throws_invalid_argument([&] {
            (void)build_element_accessibility(valid_tree, ElementAccessibilityMetadataLookup{});
        }));
    }
}

CX_TEST("gpui_accessibility", "focus_navigation_without_platform_session") {
    Element root = cx::gpui::div()
        .id("win")
        .child(Element::text("Form").id("heading"))
        .child(cx::gpui::div().id("btn-first").focusable(true))
        .child(cx::gpui::div().id("input-name").focusable(true))
        .child(cx::gpui::div().id("btn-nonfocusable").focusable(false))
        .child(cx::gpui::div().id("btn-disabled").focusable(true).enabled(false));

    ElementTree elements(std::move(root));
    elements.arrange(Rect{0, 0, 640, 480});

    const auto lookup = make_lookup({
        {"win", {1, AccessibilityRole::Window, "Dialog"}},
        {"heading", {2, std::nullopt}},
        {"btn-first", {3, AccessibilityRole::Button, "First", "", true}},
        {"input-name", {4, AccessibilityRole::TextInput, "Name", "", true}},
        {"btn-nonfocusable", {5, AccessibilityRole::Button, "Unfocusable", "", false}},
        {"btn-disabled", {6, AccessibilityRole::Button, "Disabled", "", true}},
    });

    auto snapshot = build_element_accessibility(elements, lookup);
    CX_CHECK(snapshot.tree.focused() == nullptr);

    // Move focus to first button via AccessibilityFocus.
    expect_ok(dispatch_element_accessibility_action(
        elements, snapshot, AccessibilityFocus{3}));
    CX_CHECK(elements.focused_id() == "btn-first");

    auto after_first = build_element_accessibility(elements, lookup);
    CX_REQUIRE(after_first.tree.focused() != nullptr);
    CX_CHECK(after_first.tree.focused()->id == 3);

    // Navigate focus to text input and verify prior focused node clears.
    expect_ok(dispatch_element_accessibility_action(
        elements, after_first, AccessibilityFocus{4}));
    CX_CHECK(elements.focused_id() == "input-name");

    auto after_second = build_element_accessibility(elements, lookup);
    CX_REQUIRE(after_second.tree.focused() != nullptr);
    CX_CHECK(after_second.tree.focused()->id == 4);
    CX_REQUIRE(after_second.tree.find(3) != nullptr);
    CX_CHECK(!after_second.tree.find(3)->focused);
    std::cout << "focus:" << after_first.tree.focused()->id << ","
              << after_second.tree.focused()->id << ";";

    // Reject focus on labels, non-focusable routes, disabled nodes, and unknown IDs.
    expect_error(
        dispatch_element_accessibility_action(elements, after_second, AccessibilityFocus{2}),
        AccessibilityActionErrorCode::UnsupportedRole, 2);
    expect_error(
        dispatch_element_accessibility_action(elements, after_second, AccessibilityFocus{5}),
        AccessibilityActionErrorCode::CallbackRejected, 5);
    expect_error(
        dispatch_element_accessibility_action(elements, after_second, AccessibilityFocus{6}),
        AccessibilityActionErrorCode::DisabledNode, 6);
    expect_error(
        dispatch_element_accessibility_action(elements, after_second, AccessibilityFocus{999}),
        AccessibilityActionErrorCode::MissingNode, 999);
}

CX_TEST("gpui_accessibility", "dispatches_semantic_actions_and_value_changes") {
    int submit_count = 0;
    int fallback_enter_count = 0;
    std::string field_value = "initial";

    Element root = cx::gpui::div()
        .id("win")
        .child(cx::gpui::div()
            .id("submit-btn")
            .focusable(true)
            .on_action("form.submit", [&](const Action&, cx::gpui::EventContext&) {
                ++submit_count;
            }))
        .child(cx::gpui::div()
            .id("name-input")
            .focusable(true)
            .on_action("form.set_name", [&](const Action& action, cx::gpui::EventContext&) {
                const auto* value = action.get<std::string>();
                CX_REQUIRE(value != nullptr);
                field_value = *value;
            }))
        .child(cx::gpui::div()
            .id("fallback-btn")
            .focusable(true)
            .on_input([&](const InputEvent& event, cx::gpui::EventContext& ctx) {
                const auto* ev = std::get_if<KeyEvent>(&event);
                if (ev && ev->pressed && ev->key == Key::enter) {
                    ++fallback_enter_count;
                    ctx.stop_propagation();
                }
            }))
        .child(Element::text("Status").id("status-label"))
        .child(cx::gpui::div().id("disabled-btn").focusable(true).enabled(false));

    ElementTree elements(std::move(root));
    elements.arrange(Rect{0, 0, 800, 600});

    const auto lookup = [&]() {
        return make_lookup({
            {"win", {1, AccessibilityRole::Window, "Form"}},
            {"submit-btn", {2, AccessibilityRole::Button, "Submit", "", true, false, "form.submit"}},
            {"name-input", {3, AccessibilityRole::TextInput, "Name", field_value, true, false, "", "form.set_name"}},
            {"fallback-btn", {4, AccessibilityRole::Button, "Apply", "", true}},
            {"status-label", {5, AccessibilityRole::Label, "Status", "", false}},
            {"disabled-btn", {6, AccessibilityRole::Button, "Blocked", "", true, false, "form.submit"}},
        });
    };

    const ElementAccessibilityActionFactory factory =
        [](std::string_view name, const AccessibilityAction& request) -> std::optional<Action> {
        if (const auto* change = std::get_if<AccessibilityValueChange>(&request))
            return Action::named(std::string(name), change->value);
        return Action{std::string(name)};
    };

    auto snapshot = build_element_accessibility(elements, lookup());

    // Named activation action focuses the target and triggers Element::on_action.
    expect_ok(dispatch_element_accessibility_action(
        elements, snapshot, AccessibilityActivate{2}, factory));
    CX_CHECK(submit_count == 1);
    CX_CHECK(elements.focused_id() == "submit-btn");

    // Value change routes through value_action and updates rebuilt snapshot value.
    expect_ok(dispatch_element_accessibility_action(
        elements, snapshot, AccessibilityValueChange{3, "Ada Lovelace"}, factory));
    CX_CHECK(field_value == "Ada Lovelace");
    CX_CHECK(elements.focused_id() == "name-input");
    auto updated_snapshot = build_element_accessibility(elements, lookup());
    CX_REQUIRE(updated_snapshot.tree.find(3) != nullptr);
    CX_CHECK(updated_snapshot.tree.find(3)->value == "Ada Lovelace");

    // Button without activate_action falls back to synthesized Key::enter InputEvent.
    expect_ok(dispatch_element_accessibility_action(
        elements, updated_snapshot, AccessibilityActivate{4}));
    CX_CHECK(fallback_enter_count == 1);
    CX_CHECK(elements.focused_id() == "fallback-btn");
    std::cout << "action:" << submit_count << "," << fallback_enter_count
              << ";value:" << updated_snapshot.tree.find(3)->value
              << ";focus:" << elements.focused_id() << ";";

    // Role and configuration failures.
    expect_error(
        dispatch_element_accessibility_action(elements, updated_snapshot, AccessibilityValueChange{2, "x"}, factory),
        AccessibilityActionErrorCode::UnsupportedRole, 2);
    expect_error(
        dispatch_element_accessibility_action(elements, updated_snapshot, AccessibilityActivate{3}, factory),
        AccessibilityActionErrorCode::UnsupportedRole, 3);
    expect_error(
        dispatch_element_accessibility_action(elements, updated_snapshot, AccessibilityActivate{5}, factory),
        AccessibilityActionErrorCode::UnsupportedRole, 5);
    expect_error(
        dispatch_element_accessibility_action(elements, updated_snapshot, AccessibilityActivate{6}, factory),
        AccessibilityActionErrorCode::DisabledNode, 6);
    expect_error(
        dispatch_element_accessibility_action(elements, updated_snapshot, AccessibilityValueChange{3, "missing-factory"}),
        AccessibilityActionErrorCode::CallbackRejected, 3);

    const ElementAccessibilityActionFactory mismatched_factory =
        [](std::string_view, const AccessibilityAction&) -> std::optional<Action> {
        return Action{"wrong.action"};
    };
    expect_error(
        dispatch_element_accessibility_action(
            elements, updated_snapshot, AccessibilityActivate{2}, mismatched_factory),
        AccessibilityActionErrorCode::CallbackRejected, 2);
}

CX_TEST("gpui_accessibility", "key_activation_and_stale_tree_rejection") {
    ElementTree tree1(cx::gpui::div()
        .id("win")
        .child(cx::gpui::div().id("ephemeral-btn").focusable(true)));
    tree1.arrange(Rect{0, 0, 320, 240});

    const auto lookup = make_lookup({
        {"win", {1, AccessibilityRole::Window, "Win"}},
        {"ephemeral-btn", {2, AccessibilityRole::Button, "Run", "", true}},
    });
    const auto snapshot = build_element_accessibility(tree1, lookup);

    int key_activations = 0;
    const auto key_cb = [&](const cx::gpui::AccessibilityNode& node, const AccessibilityAction& action) {
        if (!std::holds_alternative<AccessibilityActivate>(action)) return false;
        ++key_activations;
        return node.id == 2;
    };

    KeyEvent enter_press{};
    enter_press.key = Key::enter;
    enter_press.pressed = true;
    expect_ok(cx::gpui::dispatch_accessibility_key(snapshot.tree, 2, enter_press, key_cb));

    KeyEvent space_press{};
    space_press.key = Key::space;
    space_press.pressed = true;
    expect_ok(cx::gpui::dispatch_accessibility_key(snapshot.tree, 2, space_press, key_cb));
    CX_CHECK(key_activations == 2);
    std::cout << "keys:" << key_activations << ";";

    KeyEvent enter_release{};
    enter_release.key = Key::enter;
    enter_release.pressed = false;
    expect_error(
        cx::gpui::dispatch_accessibility_key(snapshot.tree, 2, enter_release, key_cb),
        AccessibilityActionErrorCode::UnsupportedRole, 2);

    // Dispatching an old snapshot against a new ElementTree without the routed ID fails cleanly.
    ElementTree tree2(cx::gpui::div().id("win"));
    tree2.arrange(Rect{0, 0, 320, 240});
    expect_error(
        dispatch_element_accessibility_action(tree2, snapshot, AccessibilityActivate{2}),
        AccessibilityActionErrorCode::CallbackRejected, 2);
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
