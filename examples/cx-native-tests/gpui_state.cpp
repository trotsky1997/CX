// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/dispatcher.hpp>
#include <cx/gpui/entities.hpp>
#include <cx/gpui/state.hpp>
#include <cx/gpui/view_context.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

CX_TEST(gpui_state, update_notifies_and_subscription_reset_stops_callbacks) {
    cx::gpui::State<int> state(3);
    std::vector<int> observed;
    auto subscription = state.subscribe([&](const int& value) { observed.push_back(value); });

    state.update([](int& value) { value += 4; });
    CX_CHECK(state.get() == 7);
    CX_CHECK(observed.size() == 1);
    CX_CHECK(observed.front() == 7);

    subscription.reset();
    state.set(9);
    CX_CHECK(state.get() == 9);
    CX_CHECK(observed.size() == 1);
}

CX_TEST(gpui_state, queued_updates_are_applied_in_order) {
    cx::gpui::State<int> state(0);
    std::vector<int> observed;
    auto subscription = state.subscribe([&](const int& value) {
        observed.push_back(value);
        if (value == 1) state.set(2);
    });

    state.set(1);
    CX_CHECK(state.get() == 2);
    CX_CHECK(observed.size() == 2);
    CX_CHECK(observed[0] == 1);
    CX_CHECK(observed[1] == 2);
}

CX_TEST(gpui_state, entity_tree_owns_hierarchy_and_rejects_invalid_lifetimes) {
    cx::gpui::EntityTree tree(3);
    const auto root = tree.create();
    CX_REQUIRE(root);
    const auto child = tree.create(*root);
    CX_REQUIRE(child);
    const auto leaf = tree.create(*child);
    CX_REQUIRE(leaf);

    CX_CHECK(tree.size() == 3);
    CX_CHECK(!tree.create(*root));
    CX_CHECK(!tree.reparent(*root, *child));
    CX_CHECK(tree.remove(*child));
    CX_CHECK(tree.size() == 1);
    CX_CHECK(tree.find(*child) == nullptr);
    CX_CHECK(tree.find(*leaf) == nullptr);
    CX_CHECK(!tree.remove(*child));
}

struct CounterView {
    int value{};
    int rendered_value{-1};
    int event_count{};

    cx::gpui::Element render(cx::gpui::Context<CounterView>&) {
        rendered_value = value;
        return cx::gpui::Element{};
    }
};

CX_TEST(gpui_state, owned_view_update_notifies_and_context_listener_updates_model) {
    cx::gpui::View<CounterView> view(std::in_place, CounterView{});
    int wake_count = 0;
    view.on_invalidate([&] { ++wake_count; });

    view.update([](CounterView& model, cx::gpui::Context<CounterView>& context) {
        model.value = 5;
        context.notify();
    });
    CX_CHECK(view.model().value == 5);
    CX_CHECK(wake_count == 1);
    CX_CHECK(view.needs_frame());

    auto listener = view.context().listener([](CounterView& model, const int& increment,
                                                cx::gpui::Context<CounterView>& context) {
        model.event_count += increment;
        context.notify();
    });
    cx::gpui::EventContext routing;
    listener(3, routing);
    CX_CHECK(view.model().event_count == 3);
    CX_CHECK(wake_count == 2);
    CX_CHECK(view.needs_frame());
}

CX_TEST(gpui_state, dispatcher_rejects_work_after_close_and_drains_accepted_work) {
    cx::gpui::Dispatcher dispatcher(1);
    int value = 0;
    CX_CHECK(dispatcher.post([&] { value = 11; }));
    CX_CHECK(!dispatcher.post([&] { value = 12; }));
    dispatcher.close();
    CX_CHECK(!dispatcher.post([&] { value = 13; }));
    CX_CHECK(dispatcher.run_pending(1) == 1);
    CX_CHECK(value == 11);
    CX_CHECK(dispatcher.pending() == 0);
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
