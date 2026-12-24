#include "cx/gpui/document_focus_restore.hpp"

#include <array>
#include <cassert>
#include <string>
#include <string_view>
#include <vector>

using namespace cx::gpui;
using namespace std::literals;

int main() {
    DocumentFocusRestore focus;
    DocumentTabsSnapshot tabs;
    tabs.tabs = {{41, "First", false}, {92, "Second", false}};
    tabs.active = 41;
    assert(focus.remember(tabs, "editor"sv));
    tabs.active = 92;
    assert(focus.remember(tabs, "search"sv));
    assert(focus.remembered(41) == "editor");
    assert(focus.remembered(92) == "search");

    const std::array targets{"editor"sv, "search"sv, "toolbar"sv};
    std::vector<std::string> attempts;
    auto accept = [&](std::string_view id) {
        attempts.emplace_back(id);
        return true;
    };
    assert(focus.restore(tabs, targets, accept));
    assert(attempts == std::vector<std::string>{"search"});

    // Closing and reopening preserves the workspace's original document ID.
    tabs.tabs.pop_back();
    attempts.clear();
    assert(!focus.restore(tabs, targets, accept));
    assert(attempts.empty());
    assert(!focus.remember(tabs, "wrong"sv));
    tabs.tabs.push_back({92, "Second", false});
    assert(focus.restore(tabs, targets, accept));
    assert(attempts == std::vector<std::string>{"search"});

    // A removed target must never be passed to the focus operation.
    const std::array changed{"toolbar"sv, "editor"sv};
    attempts.clear();
    assert(focus.restore(tabs, changed, accept));
    assert(attempts == std::vector<std::string>{"toolbar"});

    // A target can still be named but unavailable in the current scope.
    const std::array scoped{"editor"sv, "search"sv, "search"sv, "toolbar"sv};
    attempts.clear();
    assert(focus.restore(tabs, scoped, [&](std::string_view id) {
        attempts.emplace_back(id);
        return id == "toolbar";
    }));
    assert((attempts == std::vector<std::string>{"search", "editor", "toolbar"}));
    assert(focus.remembered(92) == "search");
    assert(!focus.restore(tabs, targets, [](std::string_view) { return false; }));

    assert(focus.remember(tabs, ""sv));
    assert(!focus.remembered(92));
    assert(focus.remembered(41) == "editor");
    focus.forget(41);
    assert(!focus.remembered(41));
    tabs.active = 41;
    assert(focus.remember(tabs, "editor"sv));
    focus.clear();
    assert(!focus.remembered(41));

    tabs.active = 0;
    assert(!focus.remember(tabs, "editor"sv));
    assert(!focus.restore(tabs, targets, accept));
}
