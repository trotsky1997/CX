#include "../support/cx/gpui/tabs.hpp"

#include <cassert>
#include <string>

int main() {
    cx::gpui::Tabs tabs;
    const auto a = tabs.open("A");
    const auto b = tabs.open("B");
    const auto c = tabs.open("Pinned", true);
    assert(a && b && c);
    assert(tabs.entries()[0].id == c && tabs.entries()[0].pinned);
    assert(tabs.active() == c);

    assert(tabs.select(a));
    assert(tabs.close(a));
    assert(tabs.active() == c); // Previous active tab is restored.
    assert(!tabs.contains(a));

    assert(tabs.reorder(b, 0));
    assert(tabs.entries()[0].id == c); // Unpinned reorder stays within its group.
    assert(tabs.entries()[1].id == b);
    assert(tabs.next() && tabs.active() == b);
    assert(tabs.previous() && tabs.active() == c);

    const auto geometry = tabs.visible_geometry({10, 20, 75, 30}, 40);
    assert(geometry.size() == 2);
    assert(geometry[0].x == 10 && geometry[0].width == 40);
    assert(geometry[1].x == 50 && geometry[1].width == 35);

    // Pinning and group-local reorder change display order, not the
    // most-recently-used activation history or stable identities.
    cx::gpui::Tabs history;
    const auto first = history.open("first");
    const auto second = history.open("second");
    const auto third = history.open("third", true);
    const auto fourth = history.open("fourth", true);
    assert(history.select(second) && history.select(third) && history.select(first));
    assert(history.set_pinned(second, true));
    assert(history.entries()[0].id == third && history.entries()[1].id == fourth &&
           history.entries()[2].id == second && history.entries()[3].id == first);
    assert(history.reorder(second, 0));
    assert(history.entries()[0].id == second);
    assert(history.active() == first);
    assert(history.close(fourth)); // Inactive MRU entry is removed.
    assert(history.active() == first);
    assert(history.set_pinned(third, false));
    assert(history.entries()[0].id == second && history.entries()[2].id == third);
    assert(history.reorder(first, 999)); // Clamps within the unpinned group.
    assert(history.entries()[0].id == second && history.entries()[2].id == first);
    assert(history.active() == first);
    assert(history.close(first) && history.active() == third);
    assert(history.close(third) && history.active() == second);
    assert(history.close(second) && history.empty() && history.active() == 0);
    assert(!history.select(first) && !history.set_pinned(first, true) &&
           !history.reorder(first, 0));
    assert(!history.next() && !history.previous());
    const auto reopened = history.open("reopened");
    assert(reopened > fourth && history.active() == reopened);

    cx::gpui::Tabs bounded;
    for (std::size_t i = 0; i < cx::gpui::Tabs::capacity; ++i) {
        assert(bounded.open(std::string("tab")) != 0);
    }
    assert(bounded.size() == cx::gpui::Tabs::capacity);
    assert(bounded.open("overflow") == 0);
    assert(!bounded.close(999999));
    const auto original = bounded.entries().front().id;
    const auto last = bounded.entries().back().id;
    assert(bounded.close(original));
    const auto replacement = bounded.open("replacement");
    assert(replacement > last && bounded.size() == cx::gpui::Tabs::capacity);
    assert(!bounded.contains(original) && bounded.active() == replacement);
    assert(bounded.open("full again") == 0);
    return 0;
}
