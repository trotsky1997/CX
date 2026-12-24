#pragma once

#include "text_editor.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"
#include "accessible_text_selection.hpp"

#include <limits>
#include <memory>
#include <string>
#include <utility>

namespace cx::gpui {

struct TextEditorReplace {
    static constexpr std::string_view action_name="gpui.text-editor.replace";
    std::string text;
};
struct TextEditorSelection {
    static constexpr std::string_view action_name="gpui.text-editor.selection";
    std::size_t anchor{},caret{};
};
[[nodiscard]] inline std::string text_editor_input_id(std::string_view key) {
    return std::string(key)+"/input";
}
[[nodiscard]] inline std::optional<Action> text_editor_accessibility_action(
    std::string_view name,const AccessibilityAction& request) {
    if(name!=TextEditorReplace::action_name) return std::nullopt;
    const auto* value=std::get_if<AccessibilityValueChange>(&request);
    return value?std::optional<Action>{Action::of(TextEditorReplace{value->value})}:std::nullopt;
}

class TextEditorElement : public Styled<TextEditorElement> {
public:
    using ChangeListener=std::function<void(const TextEditorChanged&,EventContext&)>;
    struct ErrorEvent { TextEditorResult result; std::string message; };
    using ErrorListener=std::function<void(const ErrorEvent&,EventContext&)>;
    TextEditorElement(std::string key,std::shared_ptr<TextEditorState> state,std::string label="Text editor")
        :key_(std::move(key)),state_(std::move(state)),label_(std::move(label)) {
        if(key_.empty() || !state_) throw std::invalid_argument("text editor element requires a key and owned state");
        style_.width=percent(100); style_.height=percent(100);
    }
    TextEditorElement& on_changed(ChangeListener listener) { changed_=std::move(listener); return *this; }
    TextEditorElement& on_error(ErrorListener listener) { error_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        state->set_enabled(style_.enabled);
        const auto changed=changed_;
        const auto error=error_;
        const auto report=[state,changed,error](TextEditorResult result,std::uint64_t before,EventContext& context) {
            const auto message=state->last_error();
            if(before!=state->generation() && changed) changed(state->last_change(),context);
            if(result!=TextEditorResult::unhandled && result!=TextEditorResult::handled &&
               result!=TextEditorResult::changed && error) error(ErrorEvent{result,message},context);
            return result==TextEditorResult::handled || result==TextEditorResult::changed;
        };
        auto input=Element::custom([](Size) { return Size{}; },
            [state,report](Scene& scene,Rect bounds) {
                const auto before=state->generation();
                state->layout(bounds);
                EventContext context;
                (void)report(TextEditorResult::handled,before,context);
                return state->paint(scene);
            });
        input.id(text_editor_input_id(key_)).w_full().h(0).grow().focusable().pointer_capture().key_context("TextEditor");
        input.on_focus([state,report](const FocusEvent& event,EventContext& context) {
            const auto before=state->generation();
            state->set_focused(event.focused);
            (void)report(TextEditorResult::handled,before,context);
        });
        input.on_input([state,report](const InputEvent& event,EventContext& context) {
            const auto before=state->generation();
            const auto result=state->handle(event);
            (void)report(result,before,context);
            if(result==TextEditorResult::unhandled) return;
            // Pointer down/up retain the ElementTree's focus/capture defaults.
            // Key/text defaults must not click the editor or traverse its Tab.
            if(!std::holds_alternative<PointerEvent>(event)) context.prevent_default();
            context.stop_propagation();
        });
        input.on_action<TextEditorReplace>([state,report](const TextEditorReplace& action,EventContext& context) {
            const auto before=state->generation();
            if(!report(state->replace_all(action.text),before,context)) context.propagate();
        });
        input.on_action<TextEditorSelection>([state,report](const TextEditorSelection& action,EventContext& context) {
            const auto before=state->generation();
            if(!report(state->set_selection(action.anchor,action.caret),before,context)) context.propagate();
        });
        input.on_action<TextEditorComposition>([state,report](const TextEditorComposition& action,EventContext& context) {
            const auto before=state->generation();
            if(!report(state->handle_composition(action),before,context)) context.propagate();
        });
        return div().id(key_).style(style_).flex_col().child(std::move(input));
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base,
        AccessibleTextSelectionPolicy policy = {false, true}) const {
        if(!base || base==std::numeric_limits<std::uint64_t>::max())
            throw std::invalid_argument("text editor accessibility IDs require available space");
        ElementAccessibilityMetadata root,input;
        root.id=base; root.role=AccessibilityRole::Group; root.label=label_;
        input.id=base+1; input.role=AccessibilityRole::TextInput; input.label=label_;
        input.focusable=true;
        return [key=key_,state=state_,policy,root=std::move(root),input=std::move(input)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            if(element.id()==key) return root;
            if(element.id()==text_editor_input_id(key)) {
                auto metadata=input;
                const auto projected=accessible_text_selection(*state,policy);
                metadata.value=projected.value.value_or(std::string{});
                metadata.selected=projected.selected;
                if(!projected.read_only) metadata.value_action=std::string(TextEditorReplace::action_name);
                metadata.text_selection=AccessibilityTextSelection{
                    projected.caret_utf8,projected.caret_utf16,
                    projected.selection_utf8.start,projected.selection_utf8.end,
                    projected.selection_utf16.start,projected.selection_utf16.end,
                    projected.read_only,projected.value.has_value(),projected.selected_text};
                return metadata;
            }
            return std::nullopt;
        };
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorState> state_;
    std::string label_;
    ChangeListener changed_;
    ErrorListener error_;
};

[[nodiscard]] inline Element text_editor_element(std::string key,std::shared_ptr<TextEditorState> state,
                                                  std::string label="Text editor") {
    return TextEditorElement(std::move(key),std::move(state),std::move(label)).render();
}

class TextEditorView : public Styled<TextEditorView> {
public:
    TextEditorView(std::string key,std::shared_ptr<TextEditorState> state,std::string label="Text editor")
        :key_(std::move(key)),state_(std::move(state)),label_(std::move(label)) {
        (void)TextEditorElement(key_,state_,label_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<TextEditorState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<TextEditorView>& context) {
        auto component=TextEditorElement(key_,state_,label_);
        component.style(style_);
        component.on_changed(context.listener(
            [](TextEditorView&,const TextEditorChanged&,Context<TextEditorView>& cx) { cx.notify(); }));
        component.on_error(context.listener(
            [](TextEditorView&,const TextEditorElement::ErrorEvent&,Context<TextEditorView>& cx) { cx.notify(); }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base,
        AccessibleTextSelectionPolicy policy = {false, true}) const {
        return TextEditorElement(key_,state_,label_).accessibility(base,policy);
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorState> state_;
    std::string label_;
};

} // namespace cx::gpui
