#pragma once

#include "element.hpp"
#include "text_field_element.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <charconv>
#include <cmath>
#include <functional>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx::gpui {

struct NumberFieldRange {
    double minimum{0.0};
    double maximum{100.0};
    double step{1.0};
};

struct NumberFieldSetValue {
    static constexpr std::string_view action_name = "gpui.number-field.set-value";
    double value{};
};

[[nodiscard]] inline std::optional<Action> number_field_accessibility_action(
    std::string_view name,const AccessibilityAction& request) {
    const auto* change=std::get_if<AccessibilityValueChange>(&request);
    if(name!=NumberFieldSetValue::action_name || !change || change->value.empty()) return {};
    double value{};
    const auto parsed=std::from_chars(change->value.data(),change->value.data()+change->value.size(),value);
    if(parsed.ec!=std::errc{} || parsed.ptr!=change->value.data()+change->value.size() || !std::isfinite(value))
        return {};
    return Action::of(NumberFieldSetValue{value});
}

class NumberFieldState : public std::enable_shared_from_this<NumberFieldState> {
public:
    enum class Result { ignored, handled, changed };

    explicit NumberFieldState(NumberFieldRange range = {}, double initial = 0.0,
                              ViewId id = 0, WidgetStyle style = {})
        : range_(range), value_(bounded(initial)), editor_(id,{},style) {
        validate_range(range_);
        value_ = bounded(initial);
        draft_ = format(value_);
        (void)editor_.set_text(draft_);
    }

    [[nodiscard]] const NumberFieldRange& range() const noexcept { return range_; }
    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] const std::string& text() const noexcept { return editor_.text(); }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] bool show_spin_controls() const noexcept { return show_spin_controls_; }

    bool set_value(double value) {
        if (!std::isfinite(value)) return false;
        const double next = bounded(value);
        const bool changed = next != value_ || editor_.text() != format(next);
        value_ = next;
        draft_ = format(next);
        (void)editor_.set_text(draft_);
        return changed;
    }

    bool set_range(NumberFieldRange range) {
        validate_range(range);
        const bool changed = range.minimum != range_.minimum || range.maximum != range_.maximum || range.step != range_.step;
        range_ = range;
        return set_value(value_) || changed;
    }

    void set_enabled(bool value) noexcept { enabled_ = value; editor_.state()->set_enabled(value); }
    void set_spin_controls(bool value) noexcept { show_spin_controls_ = value; }

    // Commits a valid finite number after clamping it to the configured bounds.
    // Invalid or empty text is reverted to the last committed value.
    bool commit() {
        double parsed{};
        if (!parse(editor_.text(), parsed)) {
            draft_ = format(value_);
            (void)editor_.set_text(draft_);
            return false;
        }
        const double next = bounded(parsed);
        const bool changed = next != value_;
        value_ = next;
        draft_ = format(value_);
        (void)editor_.set_text(draft_);
        return changed;
    }

    bool step(bool increase) {
        if (!enabled_) return false;
        const auto previous=value_;
        (void)commit();
        const double proposed=value_+(increase?range_.step:-range_.step);
        const double next=std::isfinite(proposed)?bounded(proposed):(increase?range_.maximum:range_.minimum);
        if (next == value_) return previous!=value_;
        value_ = next;
        draft_ = format(value_);
        (void)editor_.set_text(draft_);
        return true;
    }

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
        std::type_identity_t<std::function<void(Model&, double)>> on_change = {}) {
        auto self = shared_from_this();
        Element root = div();
        root.id(id).key_context("number-field").enabled(enabled_).w_full().h(36)
            .flex_row().items_center().gap(4);

        auto edit = editor_.template render<Model>(context, id + ".input",
            [self](Model&, const std::string& text) { self->draft_ = text; });
        edit.enabled(enabled_).w(0).grow().h_full();
        edit.capture_input(context.listener([self, on_change](Model& model, const InputEvent& event, Context<Model>& ctx) {
            if (!self->enabled_) { ctx.prevent_default(); ctx.stop_propagation(); return; }
            const auto* key = std::get_if<KeyEvent>(&event);
            if (key && key->pressed && (key->key == Key::enter || key->key == Key::up || key->key == Key::down)) {
                if(self->editor_.state()->composing()) { ctx.prevent_default(); ctx.stop_propagation(); return; }
                bool changed = false;
                if (key->key == Key::enter) changed = self->commit();
                else changed = self->step(key->key == Key::up);
                if (changed && on_change) on_change(model, self->value_);
                ctx.notify();
                ctx.prevent_default();
                ctx.stop_propagation();
            }
        }));
        edit.on_focus(context.listener([self,on_change](Model& model,const FocusEvent& event,Context<Model>& ctx) {
            self->editor_.state()->set_focused(event.focused);
            if(!event.focused && self->enabled_) {
                if(self->commit() && on_change) on_change(model,self->value_);
                ctx.notify();
            }
        }));
        root.child(std::move(edit));

        if (show_spin_controls_) {
            auto make_button = [&context, self, on_change, &id](std::string label, bool increase) {
                Element button = cx::gpui::text(std::move(label));
                button.id(id + (increase ? ".increment" : ".decrement")).focusable().enabled(self->enabled_)
                    .w(28).h_full();
                button.on_click(context.listener([self, on_change, increase](Model& model, const ClickEvent&, Context<Model>& ctx) {
                    if (self->step(increase)) {
                        if (on_change) on_change(model, self->value_);
                    }
                    ctx.notify();
                }));
                return button;
            };
            root.child(make_button("−", false));
            root.child(make_button("+", true));
        }

        root.template on_action<NumberFieldSetValue>(context.listener(
            [self, on_change](Model& model, const NumberFieldSetValue& request, Context<Model>& ctx) {
                if (!self->enabled_) { ctx.propagate(); return; }
                if (self->set_value(request.value)) {
                    if (on_change) on_change(model, self->value_);
                    ctx.notify();
                }
                ctx.stop_propagation();
            }));
        return root;
    }

private:
    static void validate_range(const NumberFieldRange& range) {
        if (!std::isfinite(range.minimum) || !std::isfinite(range.maximum) ||
            !std::isfinite(range.step) || range.minimum > range.maximum || range.step <= 0.0)
            throw std::invalid_argument("number field range must be finite, ordered, and have a positive step");
    }
    [[nodiscard]] double bounded(double value) const noexcept {
        if (!std::isfinite(value)) return range_.minimum;
        return value < range_.minimum ? range_.minimum : (value > range_.maximum ? range_.maximum : value);
    }
    static bool parse(std::string_view input, double& value) noexcept {
        if (input.empty()) return false;
        const auto result=std::from_chars(input.data(),input.data()+input.size(),value);
        return result.ec==std::errc{} && result.ptr==input.data()+input.size() && std::isfinite(value);
    }
    static std::string format(double value) { return std::to_string(value); }

    NumberFieldRange range_;
    double value_{};
    TextFieldElement editor_;
    std::string draft_;
    bool enabled_{true};
    bool show_spin_controls_{true};
};

// Shared binding keeps state alive while callbacks retained by an ElementTree run.
class NumberField : public std::enable_shared_from_this<NumberField> {
public:
    explicit NumberField(NumberFieldRange range = {}, double initial = 0.0,
                         ViewId id = 0, WidgetStyle style = {})
        : state_(std::make_shared<NumberFieldState>(range, initial, id, style)) {}
    [[nodiscard]] const std::shared_ptr<NumberFieldState>& state() const noexcept { return state_; }
    [[nodiscard]] double value() const noexcept { return state_->value(); }
    bool set_value(double value) { return state_->set_value(value); }
    bool set_range(NumberFieldRange range) { return state_->set_range(range); }
    void set_enabled(bool enabled) noexcept { state_->set_enabled(enabled); }
    void set_spin_controls(bool enabled) noexcept { state_->set_spin_controls(enabled); }
    [[nodiscard]] bool commit() { return state_->commit(); }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::string key,std::uint64_t base,std::string label="Number") const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-3)
            throw std::invalid_argument("number field accessibility IDs require available space");
        ElementAccessibilityMetadata root,input,decrement,increment;
        root.id=base; root.role=AccessibilityRole::Group; root.label=label;
        input.id=base+1; input.role=AccessibilityRole::TextInput; input.label=label;
        input.value=std::to_string(state_->value()); input.focusable=true;
        input.value_action=std::string(NumberFieldSetValue::action_name);
        decrement.id=base+2; decrement.role=AccessibilityRole::Button; decrement.label="Decrease "+label;
        decrement.focusable=true;
        increment.id=base+3; increment.role=AccessibilityRole::Button; increment.label="Increase "+label;
        increment.focusable=true;
        return [key=std::move(key),root=std::move(root),input=std::move(input),
                decrement=std::move(decrement),increment=std::move(increment)]
            (const Element& element)->std::optional<ElementAccessibilityMetadata> {
            if(element.id()==key) return root;
            if(element.id()==key+".input") return input;
            if(element.id()==key+".decrement") return decrement;
            if(element.id()==key+".increment") return increment;
            return {};
        };
    }

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
        std::type_identity_t<std::function<void(Model&, double)>> on_change = {}) const {
        return state_->template render<Model>(context,std::move(id),std::move(on_change));
    }
private:
    std::shared_ptr<NumberFieldState> state_;
};

} // namespace cx::gpui
