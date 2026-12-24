#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cx::gpui {

using DragTargetId = std::uint64_t;

enum class DragPayloadType { text, app_item };

struct TextDragPayload { std::string text; };
struct AppItemDragPayload { std::uint64_t id{}; };
using DragPayload = std::variant<TextDragPayload, AppItemDragPayload>;

[[nodiscard]] inline DragPayloadType drag_payload_type(const DragPayload& payload) noexcept {
    return std::holds_alternative<TextDragPayload>(payload)
        ? DragPayloadType::text : DragPayloadType::app_item;
}

struct DragTarget {
    DragTargetId id{};
    Rect bounds{};
    std::vector<DragPayloadType> allowed_types;
};

struct DragDropEvent {
    enum class Kind { enter, leave, hover, drop, cancel };
    Kind kind{};
    DragTargetId target{};
    Point position{};
    DragPayload payload{TextDragPayload{}};
};

// UI-thread-owned in-app drag state. Pointer events are supplied by the app;
// this class does not capture the OS pointer or interact with external files.
class DragDropState {
public:
    explicit DragDropState(float threshold = 4.0F) noexcept
        : threshold_(std::isfinite(threshold) ? std::max(0.0F, threshold) : 4.0F) {}

    void set_targets(std::vector<DragTarget> targets) {
        targets.erase(std::remove_if(targets.begin(), targets.end(),
                                     [](const DragTarget& t) { return t.id == 0; }), targets.end());
        targets_ = std::move(targets);
    }

    // Declares the app-owned payload at the pointer press that may start a drag.
    void pointer_down(Point position, DragPayload payload) {
        reset();
        pressed_ = true;
        origin_ = position;
        position_ = position;
        payload_ = std::move(payload);
    }

    [[nodiscard]] std::vector<DragDropEvent> pointer_move(Point position) {
        std::vector<DragDropEvent> events;
        if (!pressed_) return events;
        position_ = position;
        if (!active_) {
            const float dx = position.x - origin_.x;
            const float dy = position.y - origin_.y;
            if (!std::isfinite(dx) || !std::isfinite(dy) || dx * dx + dy * dy < threshold_ * threshold_)
                return events;
            active_ = true;
        }
        update_target(events);
        if (current_ != 0) events.push_back(event(DragDropEvent::Kind::hover, current_));
        return events;
    }

    [[nodiscard]] std::vector<DragDropEvent> pointer_up(Point position) {
        std::vector<DragDropEvent> events;
        if (!pressed_) return events;
        position_ = position;
        if (active_) {
            update_target(events);
            if (current_ != 0) events.push_back(event(DragDropEvent::Kind::drop, current_));
        }
        pressed_ = false;
        active_ = false;
        current_ = 0;
        return events;
    }

    [[nodiscard]] std::vector<DragDropEvent> cancel() {
        std::vector<DragDropEvent> events;
        if (active_) {
            if (current_ != 0) events.push_back(event(DragDropEvent::Kind::leave, current_));
            events.push_back(event(DragDropEvent::Kind::cancel, 0));
        }
        reset();
        return events;
    }

    [[nodiscard]] bool dragging() const noexcept { return active_; }
    [[nodiscard]] DragTargetId target() const noexcept { return current_; }

private:
    [[nodiscard]] DragDropEvent event(DragDropEvent::Kind kind, DragTargetId target) const {
        return {kind, target, position_, payload_};
    }

    [[nodiscard]] DragTargetId hit_target() const noexcept {
        const auto type = drag_payload_type(payload_);
        for (auto it = targets_.rbegin(); it != targets_.rend(); ++it) {
            if (contains(it->bounds, position_) &&
                std::find(it->allowed_types.begin(), it->allowed_types.end(), type) != it->allowed_types.end())
                return it->id;
        }
        return 0;
    }

    void update_target(std::vector<DragDropEvent>& events) {
        const DragTargetId next = hit_target();
        if (next == current_) return;
        if (current_ != 0) events.push_back(event(DragDropEvent::Kind::leave, current_));
        current_ = next;
        if (current_ != 0) events.push_back(event(DragDropEvent::Kind::enter, current_));
    }

    void reset() noexcept {
        pressed_ = false;
        active_ = false;
        current_ = 0;
        payload_ = TextDragPayload{};
    }

    float threshold_;
    std::vector<DragTarget> targets_;
    bool pressed_{};
    bool active_{};
    Point origin_{};
    Point position_{};
    DragPayload payload_{TextDragPayload{}};
    DragTargetId current_{};
};

} // namespace cx::gpui
