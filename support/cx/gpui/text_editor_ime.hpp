#pragma once

#include "text_editor_element.hpp"
#include "ime_win.hpp"
#include "window.hpp"

namespace cx::gpui {

// Compatibility path for hosts that explicitly route owning ImeEvent values
// as typed actions. PlatformEventAdapter now also supplies CompositionEvent
// through normal focused input; select one route per native event.
[[nodiscard]] inline Action text_editor_ime_action(const ImeEvent& event) {
    TextEditorComposition value;
    value.text=event.value.text; value.caret=event.value.cursor;
    switch(event.kind) {
    case ImeKind::start: value.kind=TextEditorComposition::Kind::start; break;
    case ImeKind::update: value.kind=TextEditorComposition::Kind::update; break;
    case ImeKind::commit: value.kind=TextEditorComposition::Kind::commit; break;
    case ImeKind::cancel: value.kind=TextEditorComposition::Kind::cancel; break;
    }
    return Action::of(std::move(value));
}

// Both current window backends expose these portable composition fields.
// Ordinary text is left to the host's existing TextEvent route.
[[nodiscard]] inline std::optional<Action> text_editor_ime_action(const WindowEvent& event) {
    TextEditorComposition value;
    value.text=event.text; value.caret=event.text_cursor;
    switch(event.kind) {
    case WindowEventKind::ime_start: value.kind=TextEditorComposition::Kind::start; break;
    case WindowEventKind::ime_update: value.kind=TextEditorComposition::Kind::update; break;
    case WindowEventKind::ime_cancel: value.kind=TextEditorComposition::Kind::cancel; break;
    case WindowEventKind::text:
        if(!event.ime_committed) return std::nullopt;
        value.kind=TextEditorComposition::Kind::commit; break;
    default: return std::nullopt;
    }
    return Action::of(std::move(value));
}

} // namespace cx::gpui
