// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/element.hpp>
#include <cx/gpui/data_table_element.hpp>
#include <cx/gpui/layout.hpp>
#include <cx/gpui/scene.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <array>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace {

namespace ui = cx::gpui;

void check_rect(const ui::Rect& actual, float x, float y, float width, float height) {
    CX_CHECK(actual.x == x);
    CX_CHECK(actual.y == y);
    CX_CHECK(actual.width == width);
    CX_CHECK(actual.height == height);
    std::cout << actual.x << "," << actual.y << "," << actual.width << "," << actual.height << ";";
}

CX_TEST("gpui_scene", "commands_and_clips") {
    ui::Scene scene(8);
    CX_CHECK(scene.complete());
    CX_REQUIRE(scene.push_clip({10, 20, 100, 80}));
    CX_CHECK(!scene.complete());
    CX_REQUIRE(scene.rect({{12, 24, 30, 40}, {}, 0}));
    CX_REQUIRE(scene.push_clip({15, 25, 10, 10}));
    CX_REQUIRE(scene.pop_clip());
    CX_CHECK(!scene.complete());
    CX_REQUIRE(scene.pop_clip());
    CX_CHECK(scene.complete());

    const auto commands = scene.commands();
    CX_REQUIRE(commands.size() == 5);
    CX_REQUIRE(std::holds_alternative<ui::PushClip>(commands[0]));
    CX_REQUIRE(std::holds_alternative<ui::DrawRect>(commands[1]));
    CX_REQUIRE(std::holds_alternative<ui::PushClip>(commands[2]));
    CX_CHECK(std::holds_alternative<ui::PopClip>(commands[3]));
    CX_CHECK(std::holds_alternative<ui::PopClip>(commands[4]));
    check_rect(std::get<ui::PushClip>(commands[0]).bounds, 10, 20, 100, 80);
    check_rect(std::get<ui::DrawRect>(commands[1]).bounds, 12, 24, 30, 40);
}

CX_TEST("gpui_scene", "capacity_and_recovery") {
    ui::Scene scene(1);
    CX_CHECK(!scene.pop_clip());
    CX_REQUIRE(scene.push_clip({0, 0, 10, 10}));
    CX_CHECK(!scene.pop_clip());
    CX_CHECK(!scene.rect({{0, 0, 1, 1}, {}, 0}));
    CX_CHECK(!scene.complete());
    CX_CHECK(scene.commands().size() == 1);
    std::cout << "before-clear:" << scene.commands().size() << "," << scene.complete() << ";";
    scene.clear();
    CX_CHECK(scene.complete());
    CX_CHECK(scene.commands().empty());
    std::cout << "cleared:" << scene.commands().size() << "," << scene.complete() << ";";
    CX_CHECK(!scene.pop_clip());
    CX_REQUIRE(scene.rect({{2, 3, 4, 5}, {}, 0}));
    CX_CHECK(scene.commands().size() == 1);
    std::cout << "commands:" << scene.commands().size() << ";";
}

CX_TEST("gpui_scene", "owned_image_rejects_missing_resources") {
    ui::Scene scene(2);
    auto lease = std::make_shared<int>(42);
    CX_CHECK(!scene.image_owned({{0, 0, 10, 10}, 1, 1}, {}, lease));
    CX_CHECK(scene.commands().empty());
    CX_CHECK(scene.owned_image_store() == nullptr);
    CX_CHECK(scene.complete());
    CX_CHECK(lease.use_count() == 1);
    std::cout << "commands:" << scene.commands().size() << ";store:" << (scene.owned_image_store()!=nullptr) << ";lease:" << lease.use_count() << ";";
}

CX_TEST("gpui_scene", "vertical_layout_geometry") {
    std::array<ui::LayoutItem, 2> items{};
    items[0].preferred = {20, 10};
    items[0].grow = 1;
    items[1].preferred = {30, 20};
    items[1].grow = 3;
    items[1].maximum.height = 35;
    items[1].cross = ui::Alignment::center;
    ui::LayoutOptions options;
    options.axis = ui::Axis::vertical;
    options.gap = 10;
    const auto bounds = ui::layout({10, 20, 100, 60}, items, options);
    CX_REQUIRE(bounds.size() == 2);
    check_rect(bounds[0], 10, 20, 100, 15);
    check_rect(bounds[1], 45, 45, 30, 35);
}

CX_TEST("gpui_scene", "shrink_respects_minimum") {
    std::array<ui::LayoutItem, 2> items{};
    items[0].preferred = {40, 10};
    items[0].minimum = {30, 0};
    items[1].preferred = {40, 10};
    ui::LayoutOptions options;
    options.axis = ui::Axis::horizontal;
    const auto bounds = ui::layout({0, 0, 50, 20}, items, options);
    CX_REQUIRE(bounds.size() == 2);
    check_rect(bounds[0], 0, 0, 30, 20);
    check_rect(bounds[1], 30, 0, 20, 20);
}

CX_TEST("gpui_scene", "empty_layout") {
    const auto none = ui::layout({0, 0, 100, 100}, {});
    CX_CHECK(none.empty());
    std::array<ui::LayoutItem, 2> items{};
    const auto collapsed = ui::layout({5, 7, 0, 0}, items);
    CX_REQUIRE(collapsed.size() == 2);
    CX_CHECK(collapsed[0].width == 0);
    CX_CHECK(collapsed[0].height == 0);
    CX_CHECK(collapsed[1].width == 0);
    CX_CHECK(collapsed[1].height == 0);
    std::cout << "empty:" << none.size() << ";collapsed:" << collapsed[0].width << "," << collapsed[0].height << "," << collapsed[1].width << "," << collapsed[1].height << ";";
}

CX_TEST("gpui_scene", "vertical_element_composition") {
    auto root = ui::div();
    root.id("column");
    auto heading = ui::text("Heading");
    heading.id("heading");
    auto body = ui::div();
    body.id("body").child("Content");
    root.child(std::move(heading)).child(std::move(body));
    CX_CHECK(root.id() == "column");
    const auto& children = root.child_elements();
    CX_REQUIRE(children.size() == 2);
    CX_CHECK(children[0].kind() == ui::Element::Kind::text);
    CX_CHECK(children[0].text_value() == "Heading");
    CX_CHECK(children[1].kind() == ui::Element::Kind::container);
    const auto& nested = children[1].child_elements();
    CX_REQUIRE(nested.size() == 1);
    CX_CHECK(nested[0].text_value() == "Content");
    std::cout << "children:" << children.size() << ";text:" << children[0].text_value() << "," << nested[0].text_value() << ";";

    // Lay out the two children as a vertical stack using explicit measurements.
    std::array<ui::LayoutItem, 2> items{};
    items[0].preferred = {80, 12};
    items[1].preferred = {80, 24};
    ui::LayoutOptions options;
    options.axis = ui::Axis::vertical;
    options.gap = 4;
    const auto bounds = ui::layout({3, 6, 80, 50}, items, options);
    CX_REQUIRE(bounds.size() == children.size());
    check_rect(bounds[0], 3, 6, 80, 12);
    check_rect(bounds[1], 3, 22, 80, 24);
}

CX_TEST("gpui_scene", "custom_paint_failure") {
    auto element = ui::Element::custom(
        [](ui::Size available) { return available; },
        [](ui::Scene& scene, ui::Rect bounds) {
            return scene.rect({bounds, {}, 0});
        });
    CX_CHECK(element.kind() == ui::Element::Kind::custom);
    ui::Scene scene(1);
    CX_REQUIRE(scene.rect({{0, 0, 4, 4}, {}, 0}));
    CX_CHECK(!scene.rect({{4, 0, 4, 4}, {}, 0}));
    CX_CHECK(scene.commands().size() == 1);
    std::cout << "commands:" << scene.commands().size() << ";";
}

CX_TEST("gpui_scene", "shared_sort_model_and_action") {
    ui::DataTableModel table({{"Name",40}, {"Group",20}},
       {{1,{"Z","x"}},{2,{"A","x"}},{3,{"B","a"}}});
    const auto action=ui::Action::of(ui::DataTableSort{0,true});
    CX_CHECK(action.name=="gpui.table.sort");
    const auto* sort=action.get<ui::DataTableSort>();
    CX_REQUIRE(sort!=nullptr);
    CX_CHECK(sort->column==0 && sort->ascending);
    const std::array<ui::DataTableSort,2> keys{ui::DataTableSort{1,true}, *sort};
    CX_REQUIRE(table.sort_by_columns(keys));
    CX_REQUIRE(table.rows().size()==3);
    CX_CHECK(table.rows()[0].id==3);
    CX_CHECK(table.rows()[1].id==2);
    CX_CHECK(table.rows()[2].id==1);
    const std::array<ui::DataTableSort,1> bad{ui::DataTableSort{2,true}};
    const bool rejected=!table.sort_by_columns(bad);
    CX_CHECK(rejected);
    CX_CHECK(table.rows()[0].id==3 && table.rows()[1].id==2 && table.rows()[2].id==1);
    std::cout << "action:" << action.name << ";keys:" << keys.size()
              << ";order:" << table.rows()[0].id << "," << table.rows()[1].id
              << "," << table.rows()[2].id << ";invalid-preserved:" << rejected << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
