#pragma once

#include "element_accessibility.hpp"
#include "view_context.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

namespace cx::gpui {

enum class ToastSeverity { info, success, warning, error };
enum class ToastDismissReason { action, programmatic, elapsed };
using ToastId = std::uint64_t;
using ToastDuration = std::chrono::milliseconds;

struct Toast {
    ToastId id{};
    ToastSeverity severity{ToastSeverity::info};
    std::string message;
    // An absent duration keeps the toast until it is explicitly dismissed.
    std::optional<ToastDuration> remaining;
    bool dismissible{true};
};

struct ToastStyle {
    Color background{40, 44, 52, 255};
    Color foreground{240, 242, 246, 255};
    Color info{65, 145, 235, 255};
    Color success{48, 165, 105, 255};
    Color warning{220, 155, 35, 255};
    Color error{220, 75, 75, 255};
    float font_size{14};
    float height{52};
    float padding{10};
    float radius{6};
    float accent_width{4};
    float dismiss_width{76};
    float gap{6};
};

[[nodiscard]] inline const char* toast_severity_label(ToastSeverity severity) noexcept {
    switch (severity) {
    case ToastSeverity::info: return "Info";
    case ToastSeverity::success: return "Success";
    case ToastSeverity::warning: return "Warning";
    case ToastSeverity::error: return "Error";
    }
    return "Info";
}

class ToastQueue {
public:
    using DismissListener = std::function<void(const Toast&, ToastDismissReason)>;

    explicit ToastQueue(std::size_t capacity = 5) : capacity_(capacity) {
        if (!capacity_) throw std::invalid_argument("toast capacity must be positive");
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] const std::vector<Toast>& items() const noexcept { return items_; }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const Toast* find(ToastId id) const noexcept {
        const auto it = std::find_if(items_.begin(), items_.end(),
            [id](const Toast& toast) { return toast.id == id; });
        return it == items_.end() ? nullptr : &*it;
    }

    void on_dismiss(DismissListener listener) { listener_ = std::move(listener); }

    // A full queue rejects the new item. IDs are never reused by this queue.
    [[nodiscard]] std::optional<ToastId> push(
        std::string message, ToastSeverity severity = ToastSeverity::info,
        std::optional<ToastDuration> duration = std::nullopt, bool dismissible = true) {
        if (duration && *duration <= ToastDuration::zero())
            throw std::invalid_argument("toast duration must be positive");
        if (items_.size() >= capacity_) return std::nullopt;
        if (!next_id_) throw std::overflow_error("toast IDs exhausted");
        const ToastId id = next_id_;
        items_.push_back(Toast{id, severity, std::move(message), duration, dismissible});
        changed();
        next_id_ = id == std::numeric_limits<ToastId>::max() ? 0 : id + 1;
        return id;
    }

    // Programmatic dismissal is allowed even for non-dismissible toasts.
    bool dismiss(ToastId id, ToastDismissReason reason = ToastDismissReason::programmatic) {
        const auto it = std::find_if(items_.begin(), items_.end(),
            [id](const Toast& toast) { return toast.id == id; });
        if (it == items_.end() || (reason == ToastDismissReason::action && !it->dismissible))
            return false;
        Toast removed = std::move(*it);
        items_.erase(it);
        changed();
        const auto listener = listener_;
        if (listener) listener(removed, reason);
        return true;
    }

    // The owner supplies elapsed time. All currently visible items age together.
    // Remove expired items before invoking listeners, allowing callbacks to edit the queue.
    bool tick(ToastDuration elapsed) {
        if (elapsed < ToastDuration::zero()) throw std::invalid_argument("elapsed time must be nonnegative");
        if (elapsed == ToastDuration::zero()) return false;
        std::vector<Toast> expired;
        expired.reserve(items_.size());
        auto it = items_.begin();
        while (it != items_.end()) {
            if (!it->remaining) { ++it; continue; }
            if (*it->remaining <= elapsed) {
                it->remaining = ToastDuration::zero();
                expired.push_back(std::move(*it));
                it = items_.erase(it);
            } else {
                *it->remaining -= elapsed;
                ++it;
            }
        }
        if(!expired.empty()) changed();
        const auto listener = listener_;
        if (listener) for (const auto& toast : expired) listener(toast, ToastDismissReason::elapsed);
        return !expired.empty();
    }

    bool clear() {
        if (items_.empty()) return false;
        std::vector<Toast> removed;
        removed.swap(items_);
        changed();
        const auto listener = listener_;
        if (listener) for (const auto& toast : removed) listener(toast, ToastDismissReason::programmatic);
        return true;
    }

private:
    void changed() noexcept { if(++revision_==0) ++revision_; }
    std::size_t capacity_;
    ToastId next_id_{1};
    std::vector<Toast> items_;
    DismissListener listener_;
    std::uint64_t revision_{1};
};

class ToastElement {
public:
    explicit ToastElement(ToastStyle style = {}) : style_(style) {
        for (float value : {style.font_size, style.height, style.padding, style.radius,
                            style.accent_width, style.dismiss_width, style.gap}) {
            if (!std::isfinite(value) || value < 0)
                throw std::invalid_argument("toast style must be finite and nonnegative");
        }
    }

    [[nodiscard]] const ToastStyle& style() const noexcept { return style_; }

    [[nodiscard]] Size measure(Size available) const noexcept {
        return {extent(available.width), std::min(extent(available.height), style_.height)};
    }

    [[nodiscard]] bool paint(Scene& scene, Rect bounds, const Toast& toast) const {
        if (!std::isfinite(bounds.x) || !std::isfinite(bounds.y)) return false;
        bounds.width = extent(bounds.width);
        bounds.height = extent(bounds.height);
        if (!bounds.width || !bounds.height) return true;
        if (!scene.rect(DrawRect{bounds, style_.background, style_.radius})) return false;
        const float accent = std::min(style_.accent_width, bounds.width);
        if (accent > 0 && !scene.rect(DrawRect{{bounds.x, bounds.y, accent, bounds.height},
                                               severity_color(toast.severity), 0})) return false;
        if (style_.font_size > 0 && bounds.height >= style_.font_size) {
            const float inset = std::min(style_.padding, bounds.width);
            const float y = bounds.y + (bounds.height - style_.font_size) / 2;
            const std::string caption = std::string(toast_severity_label(toast.severity)) + ": " + toast.message;
            if (!scene.text(DrawText{{bounds.x + inset, y}, caption, style_.foreground, style_.font_size}))
                return false;
        }
        return true;
    }

    // The snapshot owns its text and remains valid after the queue changes.
    [[nodiscard]] Element render(Toast toast) const {
        const auto snapshot = *this;
        return Element::custom(
            [snapshot](Size available) { return snapshot.measure(available); },
            [snapshot, toast = std::move(toast)](Scene& scene, Rect bounds) {
                return snapshot.paint(scene, bounds, toast);
            });
    }

private:
    static float extent(float value) noexcept {
        return std::isfinite(value) && value > 0 ? value : 0;
    }
    [[nodiscard]] Color severity_color(ToastSeverity severity) const noexcept {
        switch (severity) {
        case ToastSeverity::info: return style_.info;
        case ToastSeverity::success: return style_.success;
        case ToastSeverity::warning: return style_.warning;
        case ToastSeverity::error: return style_.error;
        }
        return style_.info;
    }
    ToastStyle style_;
};

struct ToastChanged {
    enum class Kind { pushed,dismissed,expired,cleared };
    Kind kind{};
    ToastId id{};
    ToastDismissReason reason{ToastDismissReason::programmatic};
};
struct ToastDismiss {
    static constexpr std::string_view action_name="gpui.toast.dismiss";
    ToastId id{};
};
struct ToastEnqueue {
    static constexpr std::string_view action_name="gpui.toast.enqueue";
    std::string message;
    ToastSeverity severity{ToastSeverity::info};
    std::optional<ToastDuration> duration;
    bool dismissible{true};
};
struct ToastElapsed {
    static constexpr std::string_view action_name="gpui.toast.elapsed";
    ToastDuration elapsed{};
};
struct ToastClear {
    static constexpr std::string_view action_name="gpui.toast.clear";
};
[[nodiscard]] inline std::string toast_item_id(std::string_view key,ToastId id) {
    return std::string(key)+"/"+std::to_string(id);
}
[[nodiscard]] inline std::string toast_dismiss_id(std::string_view key,ToastId id) {
    return toast_item_id(key,id)+"/dismiss";
}

class ToastStackElement : public Styled<ToastStackElement> {
public:
    using ChangeListener=std::function<void(const ToastChanged&,EventContext&)>;
    ToastStackElement(std::string key,std::shared_ptr<ToastQueue> queue,ToastStyle options={})
        :key_(std::move(key)),queue_(std::move(queue)),element_(options) {
        if(key_.empty() || !queue_) throw std::invalid_argument("toast stack requires a key and owned queue");
        style_.width=percent(100); style_.gap=options.gap;
    }
    ToastStackElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto queue=queue_; const auto listener=listener_;
        const auto dismiss=[queue,listener](ToastId id,EventContext& route) {
            if(!queue->dismiss(id,ToastDismissReason::action)) return false;
            if(listener) listener({ToastChanged::Kind::dismissed,id,ToastDismissReason::action},route);
            return true;
        };
        auto root=div().id(key_).style(style_).flex_col().focusable().key_context("Toasts");
        root.on_action<ToastDismiss>([dismiss](const ToastDismiss& action,EventContext& route) {
            if(!dismiss(action.id,route)) route.propagate();
        });
        root.on_action<ToastEnqueue>([queue,listener](const ToastEnqueue& action,EventContext& route) {
            if(action.duration && *action.duration<=ToastDuration::zero()) { route.propagate(); return; }
            const auto id=queue->push(action.message,action.severity,action.duration,action.dismissible);
            if(!id) { route.propagate(); return; }
            if(listener) listener({ToastChanged::Kind::pushed,*id},route);
        });
        root.on_action<ToastElapsed>([queue,listener](const ToastElapsed& action,EventContext& route) {
            if(action.elapsed<ToastDuration::zero()) { route.propagate(); return; }
            if(queue->tick(action.elapsed) && listener)
                listener({ToastChanged::Kind::expired,0,ToastDismissReason::elapsed},route);
        });
        root.on_action<ToastClear>([queue,listener](const ToastClear&,EventContext& route) {
            if(queue->clear() && listener) listener({ToastChanged::Kind::cleared},route);
        });
        const auto options=element_.style();
        for(const auto& toast:queue->items()) {
            const auto key=toast_item_id(key_,toast.id);
            auto content=element_.render(toast);
            content.h(options.height).shrink(0);
            if(!toast.dismissible) {
                content.id(key).w_full(); root.child(std::move(content)); continue;
            }
            content.id(key+"/message").w(0).grow().h_full();
            auto row=div().id(key).w_full().h(options.height).shrink(0).flex_row();
            auto button=Element::custom(
                [options](Size) { return Size{options.dismiss_width,options.height}; },
                [options](Scene& scene,Rect bounds) {
                    if(!scene.rect({bounds,options.background,options.radius})) return false;
                    if(bounds.width<=0 || bounds.height<options.font_size || options.font_size==0) return true;
                    return scene.text({{bounds.x+std::min(options.padding,bounds.width),
                        bounds.y+(bounds.height-options.font_size)/2},"Dismiss",options.foreground,options.font_size});
                });
            button.id(toast_dismiss_id(key_,toast.id)).w(options.dismiss_width).h_full().shrink(0).focusable()
                .border(1,Color{0,0,0,0}).focused_style(PaintStyle{}.border_color(options.info));
            button.on_click([dismiss,id=toast.id](const ClickEvent& click,EventContext& route) {
                if(click.button==MouseButton::left && dismiss(id,route)) {
                    route.prevent_default(); route.stop_propagation();
                }
            });
            button.on_action("toast.dismiss",[dismiss,id=toast.id](const Action&,EventContext& route) {
                if(!dismiss(id,route)) route.propagate();
            });
            row.child(std::move(content)).child(std::move(button)); root.child(std::move(row));
        }
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base) throw std::invalid_argument("toast accessibility requires a nonzero ID");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        ElementAccessibilityMetadata root;
        root.id=base; root.role=AccessibilityRole::Group; root.label="Notifications"; root.focusable=true;
        metadata.emplace(key_,std::move(root));
        for(const auto& toast:queue_->items()) {
            const auto available=std::numeric_limits<std::uint64_t>::max()-base;
            if(!toast.id || available<3 || toast.id-1>(available-3)/3)
                throw std::overflow_error("toast accessibility IDs exhausted");
            const auto start=base+1+(toast.id-1)*3;
            const auto key=toast_item_id(key_,toast.id);
            const auto caption=std::string(toast_severity_label(toast.severity))+": "+toast.message;
            ElementAccessibilityMetadata item;
            item.id=start; item.role=toast.dismissible?AccessibilityRole::Group:AccessibilityRole::Label;
            item.label=toast.dismissible?std::string(toast_severity_label(toast.severity)):caption;
            metadata.emplace(key,std::move(item));
            if(!toast.dismissible) continue;
            ElementAccessibilityMetadata message,dismiss;
            message.id=start+1; message.role=AccessibilityRole::Label; message.label=caption;
            dismiss.id=start+2; dismiss.role=AccessibilityRole::Button;
            dismiss.label="Dismiss "+caption; dismiss.focusable=true;
            metadata.emplace(key+"/message",std::move(message));
            metadata.emplace(toast_dismiss_id(key_,toast.id),std::move(dismiss));
        }
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_;
    std::shared_ptr<ToastQueue> queue_;
    ToastElement element_;
    ChangeListener listener_;
};

// Bind the action name to the desired keys through View::bind_keys. The action
// bubbles from the focused dismiss control, as does ordinary click activation.
class ToastView : public Styled<ToastView> {
public:
    static constexpr const char* dismiss_action = "toast.dismiss";

    explicit ToastView(std::string key, std::size_t capacity = 5, ToastStyle style = {})
        : key_(std::move(key)), queue_(std::make_shared<ToastQueue>(capacity)), element_(style) {
        if (key_.empty()) throw std::invalid_argument("toast view requires a key");
        style_.width = percent(100);
        style_.gap=style.gap;
    }

    [[nodiscard]] ToastQueue& queue() noexcept { return *queue_; }
    [[nodiscard]] const ToastQueue& queue() const noexcept { return *queue_; }
    [[nodiscard]] const std::shared_ptr<ToastQueue>& shared_queue() const noexcept { return queue_; }
    [[nodiscard]] std::string item_key(ToastId id) const { return key_ + "/" + std::to_string(id); }
    [[nodiscard]] std::string dismiss_key(ToastId id) const { return item_key(id) + "/dismiss"; }

    [[nodiscard]] std::optional<ToastId> push(std::string message, ToastSeverity severity,
        std::optional<ToastDuration> duration, bool dismissible, Context<ToastView>& context) {
        auto id = queue_->push(std::move(message), severity, duration, dismissible);
        if (id) context.notify();
        return id;
    }

    bool dismiss(ToastId id, Context<ToastView>& context,
                 ToastDismissReason reason = ToastDismissReason::programmatic) {
        const bool changed = queue_->dismiss(id, reason);
        if (changed) context.notify();
        return changed;
    }

    // Suitable for an application's explicit elapsed-time callback. Remaining
    // durations do not affect rendering, so only removals invalidate the view.
    bool tick(ToastDuration elapsed, Context<ToastView>& context) {
        const bool changed = queue_->tick(elapsed);
        if (changed) context.notify();
        return changed;
    }

    [[nodiscard]] Element render(Context<ToastView>& context) {
        auto stack=ToastStackElement(key_,queue_,element_.style());
        stack.style(style_).on_changed(context.listener(
            [](ToastView& self,const ToastChanged& event,Context<ToastView>& cx) {
                if(event.kind==ToastChanged::Kind::dismissed && event.reason==ToastDismissReason::action) {
                    std::string target=self.key_;
                    for(const auto& item:self.queue_->items()) if(item.dismissible) { target=self.dismiss_key(item.id); break; }
                    cx.request_focus(std::move(target));
                }
                cx.notify();
            }));
        return stack.render();
    }

    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t first_id) const {
        return ToastStackElement(key_,queue_,element_.style()).accessibility(first_id);
    }

private:
    std::string key_;
    std::shared_ptr<ToastQueue> queue_;
    ToastElement element_;
};

} // namespace cx::gpui

