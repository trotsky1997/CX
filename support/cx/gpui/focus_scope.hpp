#pragma once

#include "input.hpp"

#include <cstddef>
#include <algorithm>
#include <utility>
#include <vector>

namespace cx::gpui {

// UI-thread-owned focus and modal traversal state. All focus changes for the
// controlled view tree must pass through this object. View IDs are borrowed
// identifiers and must remain stable while a view is available.
class FocusScope {
public:
    using View = FocusManager::View;

    FocusScope() = default;
    FocusScope(const FocusScope&) = delete;
    FocusScope& operator=(const FocusScope&) = delete;
    FocusScope(FocusScope&&) = delete;
    FocusScope& operator=(FocusScope&&) = delete;

    // Refresh the full ordered list of available views after layout changes.
    // Disabled views remain registered but cannot receive focus.
    void set_views(std::vector<View> views);
    [[nodiscard]] ViewId focused() const noexcept;
    bool focus(ViewId id) noexcept;
    void blur() noexcept;

    // Each scope owns its traversal order. The innermost scope exclusively
    // controls focus; its IDs must also be present in the registered views.
    // An omitted or unavailable initial view falls back to the first eligible ID.
    void push_scope(std::vector<ViewId> order, ViewId initial = 0);
    // Replace the innermost scope's order, for example after a popup relayout.
    bool set_scope_order(std::vector<ViewId> order);
    // Restore the focus held before entry if it is still eligible in the parent.
    bool pop_scope() noexcept;
    [[nodiscard]] std::size_t depth() const noexcept;

    bool traverse(bool reverse = false);
    // Handles pressed Tab and Shift+Tab only. Other input remains unconsumed.
    bool handle_key(const KeyEvent& event);
    bool handle_input(const InputEvent& event);

    [[nodiscard]] ViewId captured() const noexcept;
    bool capture(ViewId id) noexcept;
    void release_capture() noexcept;

private:
    struct Scope {
        std::vector<ViewId> order;
        ViewId previous{};
    };
    [[nodiscard]] bool available(ViewId id) const noexcept;
    [[nodiscard]] bool eligible(ViewId id) const noexcept;
    [[nodiscard]] const std::vector<ViewId>& order() const noexcept;
    void repair_focus() noexcept;

    FocusManager manager_;
    std::vector<View> views_;
    std::vector<ViewId> root_order_;
    std::vector<Scope> scopes_;
};

} // namespace cx::gpui

namespace cx::gpui {
namespace focus_scope_detail {

inline std::vector<ViewId> unique_order(std::vector<ViewId> ids) {
    std::vector<ViewId> result;
    result.reserve(ids.size());
    for (const auto id : ids) {
        if (id && std::find(result.begin(), result.end(), id) == result.end())
            result.push_back(id);
    }
    return result;
}

} // namespace

inline void FocusScope::set_views(std::vector<View> views) {
    std::vector<View> unique;
    std::vector<ViewId> order_ids;
    unique.reserve(views.size());
    order_ids.reserve(views.size());
    for (const auto view : views) {
        if (!view.id || std::find(order_ids.begin(), order_ids.end(), view.id) != order_ids.end())
            continue;
        unique.push_back(view);
        order_ids.push_back(view.id);
    }
    manager_.set_views(unique);
    views_ = std::move(unique);
    root_order_ = std::move(order_ids);
    repair_focus();
}

inline ViewId FocusScope::focused() const noexcept { return manager_.focused(); }

inline bool FocusScope::available(ViewId id) const noexcept {
    return id && std::any_of(views_.begin(), views_.end(), [id](const View& view) {
        return view.id == id && view.enabled;
    });
}

inline const std::vector<ViewId>& FocusScope::order() const noexcept {
    return scopes_.empty() ? root_order_ : scopes_.back().order;
}

inline bool FocusScope::eligible(ViewId id) const noexcept {
    const auto& ids = order();
    return available(id) && std::find(ids.begin(), ids.end(), id) != ids.end();
}

inline bool FocusScope::focus(ViewId id) noexcept {
    return eligible(id) && manager_.focus(id);
}

inline void FocusScope::blur() noexcept { manager_.blur(); }

inline void FocusScope::repair_focus() noexcept {
    if (captured() && std::find(order().begin(),order().end(),captured())==order().end()) manager_.release_capture();
    if (eligible(focused())) return;
    manager_.blur();
    if (!scopes_.empty()) {
        for (const auto id : order()) {
            if (focus(id)) return;
        }
    }
}

inline void FocusScope::push_scope(std::vector<ViewId> ids, ViewId initial) {
    scopes_.push_back({focus_scope_detail::unique_order(std::move(ids)), focused()});
    if (captured() && std::find(order().begin(),order().end(),captured())==order().end()) manager_.release_capture();
    manager_.blur();
    if (!focus(initial)) repair_focus();
}

inline bool FocusScope::set_scope_order(std::vector<ViewId> ids) {
    if (scopes_.empty()) return false;
    scopes_.back().order = focus_scope_detail::unique_order(std::move(ids));
    repair_focus();
    return true;
}

inline bool FocusScope::pop_scope() noexcept {
    if (scopes_.empty()) return false;
    const auto previous = scopes_.back().previous;
    scopes_.pop_back();
    manager_.blur();
    if (!focus(previous)) repair_focus();
    return true;
}

inline std::size_t FocusScope::depth() const noexcept { return scopes_.size(); }

inline bool FocusScope::traverse(bool reverse) {
    const auto& ids = order();
    if (ids.empty()) {
        manager_.blur();
        return false;
    }
    const auto current = std::find(ids.begin(), ids.end(), focused());
    const auto count = ids.size();
    std::size_t index = current == ids.end()
        ? (reverse ? 0 : count - 1)
        : static_cast<std::size_t>(current - ids.begin());
    for (std::size_t visited = 0; visited < count; ++visited) {
        index = reverse ? (index == 0 ? count - 1 : index - 1)
                        : (index + 1 == count ? 0 : index + 1);
        if (focus(ids[index])) return true;
    }
    manager_.blur();
    return false;
}

inline bool FocusScope::handle_key(const KeyEvent& event) {
    const auto shift = static_cast<std::uint8_t>(Modifier::shift);
    if (!event.pressed || event.key != Key::tab ||
        (event.modifiers != 0 && event.modifiers != shift)) return false;
    return traverse(event.modifiers == shift);
}

inline bool FocusScope::handle_input(const InputEvent& event) {
    const auto* key = std::get_if<KeyEvent>(&event);
    return key && handle_key(*key);
}

inline ViewId FocusScope::captured() const noexcept { return manager_.captured(); }

inline bool FocusScope::capture(ViewId id) noexcept {
    const auto& ids=order();
    return std::find(ids.begin(),ids.end(),id)!=ids.end() && manager_.capture(id);
}

inline void FocusScope::release_capture() noexcept { manager_.release_capture(); }

} // namespace cx::gpui
