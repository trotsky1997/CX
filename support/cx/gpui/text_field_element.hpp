#pragma once

#include "element.hpp"
#include "text_field.hpp"
#include "view_context.hpp"

#include <memory>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

namespace cx::gpui {

// Keeps the widget alive for every callback retained by the ElementTree. The
// View owns this binding, so rebuilding an ElementTree never leaves callbacks
// pointing at a temporary render stack object.
class TextFieldElement {
public:
    explicit TextFieldElement(ViewId id, std::string initial = {}, WidgetStyle style = {})
        : field_(std::make_shared<TextField>(id, style)) {
        if (!initial.empty()) (void)field_->set_text(initial);
    }

    [[nodiscard]] const std::shared_ptr<TextField>& state() const noexcept { return field_; }
    [[nodiscard]] const std::string& text() const noexcept { return field_->text(); }
    TextField::Result set_text(std::string_view value) { return field_->set_text(value); }

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
                                 std::type_identity_t<std::function<void(Model&, const std::string&)>> on_edit = {}) const {
        const auto field = field_;
        auto element = Element::custom(
            [field](Size available) {
                const auto measured = field->measure(available);
                return measured;
            },
            [field](Scene& scene, Rect bounds) {
                field->layout(bounds);
                return field->paint(scene);
            });
        element.id(std::move(id)).focusable().pointer_capture().key_context("text-field");
        element.on_focus(context.listener(
            [field](Model&,const FocusEvent& event,Context<Model>& ctx) {
                const auto previous=field->focused();
                field->set_focused(event.focused);
                if(previous!=field->focused()) ctx.notify();
            }));
        element.on_input(context.listener(
            [field, on_edit = std::move(on_edit)](Model& model, const InputEvent& event, Context<Model>& ctx) {
                const auto anchor=field->anchor(),caret=field->caret();
                const auto result = field->handle(event);
                if (result == TextField::Result::changed) {
                    if (on_edit) on_edit(model, field->text());
                }
                if(result==TextField::Result::changed || anchor!=field->anchor() || caret!=field->caret() ||
                   (std::holds_alternative<CompositionEvent>(event) && result!=TextField::Result::unhandled)) ctx.notify();
                if(result==TextField::Result::handled || result==TextField::Result::changed) {
                    if(!std::holds_alternative<PointerEvent>(event)) ctx.prevent_default();
                    ctx.stop_propagation();
                }
            }));
        return element;
    }

private:
    std::shared_ptr<TextField> field_;
};

} // namespace cx::gpui
