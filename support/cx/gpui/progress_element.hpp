#pragma once

#include "element_accessibility.hpp"
#include "view_context.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::gpui {

enum class ProgressMode { determinate, indeterminate };

struct ProgressAccessibility {
    std::string label;
    ProgressMode mode{ProgressMode::determinate};
    // The normalized value is absent while progress is indeterminate.
    std::optional<float> value;
};

struct ProgressStyle {
    Color track{72, 78, 88, 255};
    Color fill{65, 145, 235, 255};
    Color text{235, 238, 242, 255};
    float font_size{14};
    float bar_height{6};
    float gap{4};
};

// A value model suitable for ownership by a View model. Progress is expressed
// in [0, 1]. Finite out-of-range values are clamped. The phase is supplied by
// the owner, so rendering never depends on a clock or a timer.
class ProgressElement {
public:
    explicit ProgressElement(std::string label = {}, float value = 0,
                             ProgressStyle style = {})
        : label_(std::move(label)), value_(unit(value)), style_(style) {
        require_nonnegative(style_.font_size);
        require_nonnegative(style_.bar_height);
        require_nonnegative(style_.gap);
    }

    [[nodiscard]] ProgressMode mode() const noexcept { return mode_; }
    [[nodiscard]] float value() const noexcept { return value_; }
    [[nodiscard]] float phase() const noexcept { return phase_; }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    [[nodiscard]] const ProgressStyle& style() const noexcept { return style_; }

    // Setters return whether the rendered state changed. Setting a value also
    // switches back to determinate mode.
    bool set_value(float value) {
        value = unit(value);
        const bool changed = mode_ != ProgressMode::determinate || value_ != value;
        value_ = value;
        mode_ = ProgressMode::determinate;
        return changed;
    }

    bool set_indeterminate(float phase) {
        phase = unit(phase);
        const bool changed = mode_ != ProgressMode::indeterminate || phase_ != phase;
        phase_ = phase;
        mode_ = ProgressMode::indeterminate;
        return changed;
    }

    bool set_label(std::string label) {
        if (label_ == label) return false;
        label_ = std::move(label);
        return true;
    }

    // Context may be a Context<Owner>. Notify only after a successful change.
    template<class Context>
    bool set_value(float value, Context& context) {
        const bool changed = set_value(value);
        if (changed) context.notify();
        return changed;
    }

    template<class Context>
    bool set_indeterminate(float phase, Context& context) {
        const bool changed = set_indeterminate(phase);
        if (changed) context.notify();
        return changed;
    }

    template<class Context>
    bool set_label(std::string label, Context& context) {
        const bool changed = set_label(std::move(label));
        if (changed) context.notify();
        return changed;
    }

    [[nodiscard]] ProgressAccessibility accessibility() const {
        return {label_, mode_, mode_ == ProgressMode::determinate
            ? std::optional<float>{value_} : std::nullopt};
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::string key,std::uint64_t id) const {
        if(key.empty() || !id) throw std::invalid_argument("progress accessibility requires a key and nonzero ID");
        ElementAccessibilityMetadata info;
        info.id=id; info.role=AccessibilityRole::ProgressBar; info.label=label_;
        if(mode_==ProgressMode::determinate) info.value=std::to_string(value_*100)+"%";
        return [key=std::move(key),info=std::move(info)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            return element.id()==key?std::optional<ElementAccessibilityMetadata>{info}:std::nullopt;
        };
    }

    [[nodiscard]] Size measure(Size available) const noexcept {
        const float width = extent(available.width);
        const float height = extent(available.height);
        const float desired = (label_.empty() ? 0 : style_.font_size + style_.gap)
                            + style_.bar_height;
        return {width, std::min(height, desired)};
    }

    // Paint within the supplied layout bounds. A short layout gives the bar
    // priority and omits the label when there is insufficient vertical space.
    [[nodiscard]] bool paint(Scene& scene, Rect bounds) const {
        if (!std::isfinite(bounds.x) || !std::isfinite(bounds.y)) return false;
        const float width = extent(bounds.width);
        const float height = extent(bounds.height);
        if (width == 0 || height == 0) return true;
        const float bar_height = std::min(style_.bar_height, height);
        const bool show_label = !label_.empty() && style_.font_size > 0 &&
            height >= style_.font_size + style_.gap + bar_height;
        if (show_label && !scene.text(DrawText{{bounds.x, bounds.y}, label_,
                                               style_.text, style_.font_size})) return false;
        if (bar_height == 0) return true;
        const Rect track{bounds.x, bounds.y + height - bar_height, width, bar_height};
        if (!scene.rect(DrawRect{track, style_.track, bar_height / 2})) return false;
        float offset = 0;
        float fraction = value_;
        if (mode_ == ProgressMode::indeterminate) {
            // A segment travels from the leading to the trailing edge.
            fraction = 0.3f;
            offset = (1 - fraction) * phase_;
        }
        const float fill_width = width * fraction;
        if (fill_width <= 0) return true;
        const Rect fill{bounds.x + width * offset, track.y, fill_width, bar_height};
        return scene.rect(DrawRect{fill, style_.fill,
                                   std::min(bar_height, fill_width) / 2});
    }

    // The Element captures a snapshot, so an existing tree remains valid when
    // its owning model changes. Rebuild the tree after notifying its context.
    [[nodiscard]] Element render() const {
        auto snapshot = *this;
        return Element::custom(
            [snapshot](Size available) { return snapshot.measure(available); },
            [snapshot](Scene& scene, Rect bounds) { return snapshot.paint(scene, bounds); });
    }

private:
    static float unit(float value) {
        if (!std::isfinite(value)) throw std::invalid_argument("progress must be finite");
        return std::clamp(value, 0.0f, 1.0f);
    }
    static void require_nonnegative(float value) {
        if (!std::isfinite(value) || value < 0)
            throw std::invalid_argument("progress style must be finite and nonnegative");
    }
    static float extent(float value) noexcept {
        return std::isfinite(value) && value > 0 ? value : 0;
    }

    std::string label_;
    float value_{};
    float phase_{};
    ProgressMode mode_{ProgressMode::determinate};
    ProgressStyle style_;
};

class ProgressView : public Styled<ProgressView> {
public:
    ProgressView(std::string key,ProgressElement progress=ProgressElement{})
        :key_(std::move(key)),progress_(std::move(progress)) {
        if(key_.empty()) throw std::invalid_argument("progress view requires a key");
        style_.width=percent(100); style_.height=cx::gpui::px(24);
    }
    [[nodiscard]] ProgressElement& progress() noexcept { return progress_; }
    [[nodiscard]] const ProgressElement& progress() const noexcept { return progress_; }
    [[nodiscard]] Element render(Context<ProgressView>&) {
        auto result=progress_.render(); result.id(key_).style(style_); return result;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t id) const {
        return progress_.accessibility(key_,id);
    }
private:
    std::string key_;
    ProgressElement progress_;
};

} // namespace cx::gpui
