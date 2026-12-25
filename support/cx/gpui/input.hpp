#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cx::gpui {

using ViewId = std::uint64_t;

// ViewId zero represents the absence of a view.
enum class Key {
    unknown,
    tab,
    enter,
    escape,
    space,
    left,
    right,
    up,
    down,
    home,
    end,
    backspace,
    delete_key,
    a,
    c,
    v,
    x,
    z,
    f,
    g,
    f5,
    f6,
    y
};

enum class MouseButton { none, left, middle, right };

enum class Modifier : std::uint8_t {
    none = 0,
    shift = 1u << 0,
    control = 1u << 1,
    alt = 1u << 2,
    super = 1u << 3
};

constexpr std::uint8_t operator|(Modifier lhs, Modifier rhs) noexcept {
    return static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs);
}

constexpr std::uint8_t operator|(std::uint8_t lhs, Modifier rhs) noexcept {
    return lhs | static_cast<std::uint8_t>(rhs);
}

struct PointerEvent {
    enum class Kind { move, down, up, wheel, leave, cancel };
    Kind kind{};
    Point position{};
    MouseButton button{MouseButton::none};
    // Logical-pixel scroll deltas; positive right/down. Native wheel steps
    // pass through PlatformEventAdapter before reaching normal UI controls.
    float wheel_x{};
    float wheel_y{};
};

struct KeyEvent {
    Key key{Key::unknown};
    bool pressed{};
    std::uint8_t modifiers{};
    bool repeat{};
};

struct TextEvent {
    std::string utf8;
};

// Owning native input-method update, routed to the currently focused element.
// Offsets refer to UTF-8 bytes within text, at code-point boundaries.
struct CompositionEvent {
    enum class Kind { start, update, commit, cancel };
    Kind kind{Kind::update};
    std::string text;
    std::size_t caret{};
    std::size_t selection_begin{},selection_end{};
    // True when the native commit belongs to an earlier start. A field whose
    // composition was cancelled by focus/editing must not begin a new one.
    bool continuation{};
};

using InputEvent = std::variant<PointerEvent, KeyEvent, TextEvent, CompositionEvent>;

// Stores UI-thread-owned focus and pointer-capture state. The caller refreshes
// the ordered view list as layout or visibility changes.
class FocusManager {
public:
    struct View {
        ViewId id{};
        bool enabled{true};
    };

    void set_views(std::vector<View> views) {
        views.erase(std::remove_if(views.begin(), views.end(),
                                  [](const View& view) { return view.id == 0; }),
                     views.end());
        views_ = std::move(views);
        if (!is_enabled(focused_)) focused_ = 0;
        if (!contains(captured_)) captured_ = 0;
    }

    [[nodiscard]] ViewId focused() const noexcept { return focused_; }

    bool focus(ViewId id) noexcept {
        if (!is_enabled(id)) return false;
        focused_ = id;
        return true;
    }

    void blur() noexcept { focused_ = 0; }

    // Moves to the next enabled view. With no current focus, forward traversal
    // starts at the first view and reverse traversal starts at the last.
    bool traverse(bool reverse = false) noexcept {
        std::vector<ViewId> enabled;
        enabled.reserve(views_.size());
        for (const auto& view : views_) {
            if (view.enabled) enabled.push_back(view.id);
        }
        if (enabled.empty()) {
            focused_ = 0;
            return false;
        }

        const auto current = std::find(enabled.begin(), enabled.end(), focused_);
        if (current == enabled.end()) {
            focused_ = reverse ? enabled.back() : enabled.front();
            return true;
        }
        const auto index = static_cast<std::size_t>(current - enabled.begin());
        focused_ = reverse
            ? enabled[(index + enabled.size() - 1) % enabled.size()]
            : enabled[(index + 1) % enabled.size()];
        return true;
    }

    [[nodiscard]] ViewId captured() const noexcept { return captured_; }

    bool capture(ViewId id) noexcept {
        if (!contains(id)) return false;
        captured_ = id;
        return true;
    }

    void release_capture() noexcept { captured_ = 0; }

private:
    [[nodiscard]] bool contains(ViewId id) const noexcept {
        return id != 0 && std::any_of(views_.begin(), views_.end(),
                                     [id](const View& view) { return view.id == id; });
    }

    [[nodiscard]] bool is_enabled(ViewId id) const noexcept {
        return id != 0 && std::any_of(views_.begin(), views_.end(),
                                     [id](const View& view) {
                                         return view.id == id && view.enabled;
                                     });
    }

    std::vector<View> views_;
    ViewId focused_{};
    ViewId captured_{};
};

} // namespace cx::gpui
