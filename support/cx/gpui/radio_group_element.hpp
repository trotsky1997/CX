#pragma once

#include "element.hpp"
#include "widgets.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx::gpui {

struct RadioGroupItem {
    std::uint64_t id{};
    std::string label;
    std::string value;
    bool enabled{true};
};

struct RadioGroupSelectionChanged {
    std::optional<std::uint64_t> previous;
    std::optional<std::uint64_t> selected;
    std::optional<std::string> previous_value;
    std::optional<std::string> value;
};

struct RadioGroupChoose {
    static constexpr std::string_view action_name = "gpui.radio.choose";
    std::uint64_t id{};
};

struct RadioGroupNavigate {
    static constexpr std::string_view action_name = "gpui.radio.navigate";
    enum class Direction { left, right, up, down, first, last };
    Direction direction{Direction::right};
};

// Accessibility information for the group and its individual radio buttons.
struct RadioGroupAccessibility {
    enum class Role { radio_group, radio_button };
    Role role{Role::radio_group};
    std::string id;
    std::string label;
    bool enabled{true};
    std::optional<bool> checked;
};

class RadioGroupState {
public:
    using Callback = std::function<void(const RadioGroupSelectionChanged&)>;

    explicit RadioGroupState(std::vector<RadioGroupItem> items = {},
                             std::optional<std::uint64_t> selected = {}) {
        if (!valid_items(items)) throw std::invalid_argument("radio item IDs must be unique");
        items_ = std::move(items);
        if (selected) {
            const auto* item = find(*selected);
            if (!item || !item->enabled) throw std::invalid_argument("invalid radio selection");
        }
        selected_ = selected;
    }

    [[nodiscard]] const std::vector<RadioGroupItem>& items() const noexcept { return items_; }
    [[nodiscard]] std::optional<std::uint64_t> selected() const noexcept { return selected_; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const RadioGroupItem* find(std::uint64_t id) const noexcept {
        const auto it = std::find_if(items_.begin(), items_.end(),
            [id](const RadioGroupItem& item) { return item.id == id; });
        return it == items_.end() ? nullptr : &*it;
    }
    [[nodiscard]] const RadioGroupItem* selected_item() const noexcept {
        return selected_ ? find(*selected_) : nullptr;
    }
    [[nodiscard]] std::optional<std::string> value() const {
        const auto* item = selected_item();
        return item ? std::optional<std::string>(item->value) : std::nullopt;
    }
    void on_selection_changed(Callback callback) { callback_ = std::move(callback); }
    void on_repaint(std::function<void()> callback) { repaint_ = std::move(callback); }

    void set_enabled(bool enabled) {
        if (enabled_ == enabled) return;
        enabled_ = enabled;
        changed(selected_, value());
    }

    bool set_items(std::vector<RadioGroupItem> items) {
        if (!valid_items(items)) return false;
        const auto previous = selected_;
        const auto previous_value = value();
        items_ = std::move(items);
        if (selected_) {
            const auto* item = find(*selected_);
            if (!item || !item->enabled) selected_.reset();
        }
        changed(previous, previous_value);
        return true;
    }

    // Programmatic selection is available while the group is disabled.
    bool select(std::optional<std::uint64_t> id) {
        if (id) {
            const auto* item = find(*id);
            if (!item || !item->enabled) return false;
        }
        if (selected_ == id) return true;
        const auto previous = selected_;
        const auto previous_value = value();
        selected_ = id;
        changed(previous, previous_value);
        return true;
    }

    bool choose(std::uint64_t id) {
        return enabled_ && select(id);
    }

    bool navigate(RadioGroupNavigate::Direction direction) {
        if (!enabled_ || items_.empty()) return false;
        using Direction = RadioGroupNavigate::Direction;
        const bool reverse = direction == Direction::left || direction == Direction::up ||
                             direction == Direction::last;
        const bool edge = direction == Direction::first || direction == Direction::last;
        std::size_t start = reverse ? items_.size() - 1 : 0;
        if (!edge && selected_) {
            for (std::size_t i = 0; i < items_.size(); ++i) {
                if (items_[i].id == *selected_) {
                    start = reverse ? (i == 0 ? items_.size() - 1 : i - 1)
                                    : (i + 1 == items_.size() ? 0 : i + 1);
                    break;
                }
            }
        }
        std::size_t index = start;
        for (std::size_t count = 0; count < items_.size(); ++count) {
            if (items_[index].enabled) return select(items_[index].id);
            index = reverse ? (index == 0 ? items_.size() - 1 : index - 1)
                            : (index + 1 == items_.size() ? 0 : index + 1);
        }
        return false;
    }

    [[nodiscard]] std::vector<RadioGroupAccessibility> accessibility(
        std::string_view key, std::string_view label) const {
        std::vector<RadioGroupAccessibility> result;
        result.push_back({RadioGroupAccessibility::Role::radio_group, std::string(key),
                          std::string(label), enabled_, std::nullopt});
        for (const auto& item : items_) {
            result.push_back({RadioGroupAccessibility::Role::radio_button,
                item_id(key, item.id), item.label, enabled_ && item.enabled, selected_ == item.id});
        }
        return result;
    }

    [[nodiscard]] static std::string item_id(std::string_view key, std::uint64_t id) {
        return std::string(key) + "/item/" + std::to_string(id);
    }

private:
    static bool valid_items(const std::vector<RadioGroupItem>& items) {
        if(items.size()>4096) return false;
        std::unordered_set<std::uint64_t> ids;
        for (const auto& item : items) if (!item.id || !ids.insert(item.id).second) return false;
        return true;
    }
    void changed(std::optional<std::uint64_t> previous, const std::optional<std::string>& previous_value) {
        if (++revision_ == 0) ++revision_;
        RadioGroupSelectionChanged event{previous, selected_, previous_value, value()};
        const auto callback = callback_;
        const auto repaint = repaint_;
        if ((event.previous != event.selected || event.previous_value != event.value) && callback)
            callback(event);
        if (repaint) repaint();
    }
    std::vector<RadioGroupItem> items_;
    std::optional<std::uint64_t> selected_;
    bool enabled_{true};
    std::uint64_t revision_{1};
    Callback callback_;
    std::function<void()> repaint_;
};

struct RadioGroupStyle {
    float width{240};
    float row_height{32};
    float gap{4};
    float indicator_size{18};
    float padding{6};
    float font_size{14};
    Color foreground{rgb(0xf0f4fa)};
    Color muted{rgb(0x8995a4)};
    Color background{rgb(0x202a37)};
    Color border{rgb(0x607b9b)};
    Color selected{rgb(0x8bbcff)};
};

// The returned tree retains the state. Rebuild the view after item or selection
// changes to update layout and accessibility snapshots in the host.
[[nodiscard]] inline Element radio_group_element(std::string key, std::string label,
    std::shared_ptr<RadioGroupState> state, RadioGroupStyle style = {},
    std::function<void(const RadioGroupSelectionChanged&,EventContext&)> listener={}) {
    if (key.empty() || !state) throw std::invalid_argument("radio group requires a key and state");
    if (!std::isfinite(style.width) || !std::isfinite(style.row_height) ||
        !std::isfinite(style.indicator_size) || !std::isfinite(style.padding) ||
        !std::isfinite(style.font_size) || !std::isfinite(style.gap) ||
        style.width < 0 || style.row_height < 0 || style.indicator_size < 0 ||
        style.padding < 0 || style.font_size < 0 || style.gap < 0)
        throw std::invalid_argument("radio group dimensions must be finite and nonnegative");

    Element group;
    group.id(key).flex_col().gap(style.gap).w(style.width).focusable(state->enabled()).key_context("RadioGroup");
    group.enabled(state->enabled());
    const auto operate=[state,listener](auto function,EventContext& route) {
        const auto previous=state->selected(); const auto value=state->value();
        const auto revision=state->revision();
        if(!function()) return false;
        if(revision!=state->revision() && listener)
            listener(RadioGroupSelectionChanged{previous,state->selected(),value,state->value()},route);
        return true;
    };
    group.on_action<RadioGroupChoose>([state,operate](const RadioGroupChoose& action, EventContext& route) {
        if(!operate([&] { return state->choose(action.id); },route)) route.propagate();
    });
    group.on_action<RadioGroupNavigate>([state,operate](const RadioGroupNavigate& action, EventContext& route) {
        if(!operate([&] { return state->navigate(action.direction); },route)) route.propagate();
    });
    group.on_input([state,operate](const InputEvent& event,EventContext& route) {
        const auto* key=std::get_if<KeyEvent>(&event);
        if(!key || !key->pressed || key->modifiers) return;
        using Direction=RadioGroupNavigate::Direction;
        Direction direction;
        switch(key->key) {
        case Key::left: direction=Direction::left; break;
        case Key::right: direction=Direction::right; break;
        case Key::up: direction=Direction::up; break;
        case Key::down: direction=Direction::down; break;
        case Key::home: direction=Direction::first; break;
        case Key::end: direction=Direction::last; break;
        default: return;
        }
        if(operate([&] { return state->navigate(direction); },route)) {
            route.prevent_default(); route.stop_propagation();
        }
    });
    // Keep the accessible group label available to ordinary element consumers.
    (void)label;
    for (const auto& item : state->items()) {
        const auto id = item.id;
        const auto caption = item.label;
        auto row = Element::custom(
            [style](Size) { return Size{style.width, style.row_height}; },
            [state, style, id, caption](Scene& scene, Rect bounds) {
                const auto* current = state->find(id);
                if (!current) return false;
                const bool enabled = state->enabled() && current->enabled;
                const bool checked = state->selected() == id;
                const float diameter = std::min(style.indicator_size, bounds.height);
                const float x = bounds.x + style.padding;
                const float y = bounds.y + (bounds.height - diameter) / 2;
                const Color outline = enabled ? style.border : style.muted;
                scene.rect(DrawRect{{bounds.x, bounds.y, bounds.width, bounds.height}, style.background, 4});
                scene.rect(DrawRect{{x, y, diameter, diameter}, outline, diameter / 2});
                if (diameter > 2) {
                    scene.rect(DrawRect{{x + 1, y + 1, diameter - 2, diameter - 2},
                                        style.background, (diameter - 2) / 2});
                }
                if (checked && diameter > 6) {
                    scene.rect(DrawRect{{x + 4, y + 4, diameter - 8, diameter - 8},
                        enabled ? style.selected : style.muted, (diameter - 8) / 2});
                }
                scene.text(DrawText{{x + diameter + style.padding,
                    bounds.y + (bounds.height - style.font_size) / 2}, caption,
                    enabled ? style.foreground : style.muted, style.font_size});
                return scene.complete();
            });
        row.id(RadioGroupState::item_id(key, id)).w_full().h(style.row_height);
        row.on_click([state, id,operate](const ClickEvent& event, EventContext& route) {
            if (event.button == MouseButton::left && operate([&] { return state->choose(id); },route)) {
                route.prevent_default(); route.stop_propagation();
            }
        });
        row.border(1,Color{0,0,0,0}).focused_style(PaintStyle{}.border_color(style.selected));
        row.enabled(state->enabled() && item.enabled);
        group.child(std::move(row));
    }
    return group;
}

[[nodiscard]] inline ElementAccessibilityMetadataLookup radio_group_accessibility(
    std::string key,std::string label,const RadioGroupState& state,std::uint64_t base) {
    if(!base || base==std::numeric_limits<std::uint64_t>::max())
        throw std::invalid_argument("radio accessibility IDs require available space");
    std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
    ElementAccessibilityMetadata group;
    group.id=base; group.role=AccessibilityRole::Group; group.label=std::move(label); group.focusable=true;
    metadata.emplace(key,std::move(group));
    for(const auto& item:state.items()) {
        if(item.id>std::numeric_limits<std::uint64_t>::max()-base-1)
            throw std::overflow_error("radio accessibility IDs exhausted");
        ElementAccessibilityMetadata radio;
        radio.id=base+1+item.id; radio.role=AccessibilityRole::RadioButton; radio.label=item.label;
        radio.value=item.value; radio.focusable=true; radio.checked=state.selected()==item.id;
        metadata.emplace(RadioGroupState::item_id(key,item.id),std::move(radio));
    }
    return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
        const auto found=metadata.find(element.id());
        return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
    };
}

class RadioGroupElement : public Styled<RadioGroupElement> {
public:
    using ChangeListener=std::function<void(const RadioGroupSelectionChanged&,EventContext&)>;
    RadioGroupElement(std::string key,std::string label,std::shared_ptr<RadioGroupState> state,RadioGroupStyle options={})
        :key_(std::move(key)),label_(std::move(label)),state_(std::move(state)),options_(options) {
        if(key_.empty() || !state_) throw std::invalid_argument("radio group requires a key and owned state");
        style_.width=cx::gpui::px(options_.width); style_.gap=options_.gap;
    }
    RadioGroupElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        auto result=radio_group_element(key_,label_,state_,options_,listener_);
        auto combined=style_; combined.enabled=combined.enabled && state_->enabled();
        result.style(combined); return result;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return radio_group_accessibility(key_,label_,*state_,base);
    }
private:
    std::string key_,label_;
    std::shared_ptr<RadioGroupState> state_;
    RadioGroupStyle options_;
    ChangeListener listener_;
};

class RadioGroupView {
public:
    RadioGroupView(std::string key, std::string label, std::shared_ptr<RadioGroupState> state,
                   RadioGroupStyle style = {})
        : key_(std::move(key)), label_(std::move(label)), state_(std::move(state)), style_(style) {
        if (key_.empty() || !state_) throw std::invalid_argument("radio group requires a key and state");
    }
    [[nodiscard]] Element render() const { return radio_group_element(key_, label_, state_, style_); }
    [[nodiscard]] const std::shared_ptr<RadioGroupState>& state() const noexcept { return state_; }
    [[nodiscard]] Element render(Context<RadioGroupView>& context) {
        return RadioGroupElement(key_,label_,state_,style_).on_changed(context.listener(
            [](RadioGroupView& self,const RadioGroupSelectionChanged& changed,Context<RadioGroupView>& cx) {
                if(changed.selected) cx.request_focus(RadioGroupState::item_id(self.key_,*changed.selected));
                cx.notify();
            })).render();
    }
    [[nodiscard]] std::vector<RadioGroupAccessibility> accessibility() const {
        return state_->accessibility(key_, label_);
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return radio_group_accessibility(key_,label_,*state_,base);
    }
private:
    std::string key_, label_;
    std::shared_ptr<RadioGroupState> state_;
    RadioGroupStyle style_;
};

} // namespace cx::gpui
