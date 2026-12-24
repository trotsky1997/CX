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

    cx::gpui::Tabs bounded;
    for (std::size_t i = 0; i < cx::gpui::Tabs::capacity; ++i) {
        assert(bounded.open(std::string("tab")) != 0);
    }
    assert(bounded.size() == cx::gpui::Tabs::capacity);
    assert(bounded.open("overflow") == 0);
    assert(!bounded.close(999999));
    return 0;
}
