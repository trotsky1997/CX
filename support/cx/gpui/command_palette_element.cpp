// SPDX-License-Identifier: Apache-2.0
#include "command_palette_element.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cx::gpui {
namespace {
WidgetStyle query_style(const PaletteStyle& style) {
    WidgetStyle result;
    result.foreground = style.foreground; result.background = style.input_background;
    result.hover_background = style.input_background; result.disabled_foreground = style.muted;
    result.disabled_background = style.input_background; result.focus_color = style.focus;
    result.font_size = style.font_size; result.padding = 8; result.corner_radius = 3;
    return result;
}
}
CommandPaletteState::CommandPaletteState(ViewId input_id, std::vector<PaletteCommand> commands,
    PaletteStyle style, PaletteLimits limits)
    : style_(style), limits_(limits), model_(limits.commands, limits.query_bytes), query_(input_id, query_style(style), limits.query_bytes) {
    if (!input_id || !limits.commands || limits.commands > static_cast<std::size_t>((std::numeric_limits<int>::max)()) || !limits.query_bytes || !limits.visible_rows)
        throw std::invalid_argument("command palette requires a nonzero input id and positive finite command/query/row bounds");
    if (!std::isfinite(style.width) || !std::isfinite(style.query_height) || !std::isfinite(style.row_height) ||
        !std::isfinite(style.padding) || !std::isfinite(style.font_size) || style.width <= 0 || style.query_height <= 0 ||
        style.row_height <= 0 || style.padding < 0 || style.font_size <= 1)
        throw std::invalid_argument("command palette dimensions must be finite and positive");
    if (!replace_commands(std::move(commands))) throw std::invalid_argument("command palette commands require unique nonempty ids/titles and real named actions within the configured bound");
}
bool CommandPaletteState::replace_commands(std::vector<PaletteCommand> commands) {
    CommandPalette next(limits_.commands, limits_.query_bytes);
    for (const auto& command : commands) {
        if (command.action.name.empty() || command.id.find('\0') != std::string::npos || command.title.find('\0') != std::string::npos ||
            !next.register_action({command.id, command.title, command.shortcut, command.context})) return false;
    }
    if (!next.set_query(query_.text())) return false;
    commands_ = std::move(commands); model_ = std::move(next); ++revision_; error_.clear(); select_first_enabled();
    query_focus_=open_; return true;
}
const PaletteCommand* CommandPaletteState::find(std::string_view id) const noexcept {
    const auto found = std::find_if(commands_.begin(), commands_.end(), [&](const PaletteCommand& command) { return command.id == id; });
    return found == commands_.end() ? nullptr : &*found;
}
const PaletteCommand* CommandPaletteState::visible_at(std::size_t index) const noexcept {
    const auto* visible = model_.visible_at(index); return visible ? find(visible->id) : nullptr;
}
bool CommandPaletteState::visible(std::string_view id) const noexcept {
    for (std::size_t index = 0; index < size(); ++index) if (const auto* item = model_.visible_at(index); item && item->id == id) return true;
    return false;
}
std::optional<std::size_t> CommandPaletteState::selection() const noexcept {
    const auto current = model_.selection();
    const auto* command = current ? visible_at(*current) : nullptr;
    return command && command->enabled ? current : std::nullopt;
}
void CommandPaletteState::select_first_enabled() {
    for (std::size_t index = 0; index < size(); ++index) {
        if (selection()) return;
        model_.move_selection(1);
    }
}
bool CommandPaletteState::move(int delta) {
    const auto previous = selection();
    for (std::size_t index = 0; index < size(); ++index) {
        model_.move_selection(delta);
        if (selection()) break;
    }
    return selection() != previous;
}
std::size_t CommandPaletteState::first_visible() const noexcept {
    const auto selected = selection().value_or(0);
    return selected >= limits_.visible_rows ? selected - limits_.visible_rows + 1 : 0;
}
std::size_t CommandPaletteState::visible_count() const noexcept { return std::min(limits_.visible_rows, size() - first_visible()); }
void CommandPaletteState::open(std::string return_focus, bool clear_query) {
    return_focus_ = std::move(return_focus); open_ = true; query_focus_=true; error_.clear();
    if (clear_query) { (void)query_.set_text(""); (void)model_.set_query(""); ++revision_; select_first_enabled(); }
    query_.set_focused(true); (void)query_.set_selection(query_.text().size(), query_.text().size());
}
void CommandPaletteState::close() { open_ = false; query_focus_=false; query_.set_focused(false); }
CommandPaletteState::Result CommandPaletteState::set_query(std::string_view value) {
    if (!open_) return Result::ignored;
    if (value == query_.text()) return Result::handled;
    return edit_result(query_.set_text(value));
}
CommandPaletteState::Result CommandPaletteState::edit_result(TextField::Result result) {
    switch (result) {
    case TextField::Result::changed:
        if (!model_.set_query(query_.text())) { error_ = "Command query exceeds its configured bound"; return Result::rejected; }
        ++revision_; query_focus_=true; error_.clear(); select_first_enabled(); return Result::changed;
    case TextField::Result::handled: return Result::handled;
    case TextField::Result::unhandled: return Result::ignored;
    case TextField::Result::invalid_utf8: error_ = "Command query requires valid UTF-8"; break;
    case TextField::Result::line_break: error_ = "Command query is a single line"; break;
    case TextField::Result::too_large: error_ = "Command query exceeds its configured byte bound"; break;
    case TextField::Result::ime_error: error_ = "Command query composition was rejected"; break;
    case TextField::Result::clipboard_error: error_=query_.last_error(); break;
    }
    return Result::rejected;
}
CommandPaletteState::Result CommandPaletteState::handle(const InputEvent& event) {
    if (!open_) return Result::ignored;
    query_.set_focused(true);
    if(query_.composing()) {
        if(const auto* key=std::get_if<KeyEvent>(&event);key && key->pressed && key->modifiers==0) {
            if(key->key==Key::enter || key->key==Key::up || key->key==Key::down) return Result::handled;
            if(key->key==Key::escape) return edit_result(query_.handle(event));
        }
    }
    if (const auto* key = std::get_if<KeyEvent>(&event); key && key->pressed && key->modifiers == 0) {
        switch (key->key) {
        case Key::up: return move(-1) ? Result::changed : Result::handled;
        case Key::down: return move(1) ? Result::changed : Result::handled;
        case Key::escape: close(); return Result::closed;
        case Key::enter:
            if (!key->repeat) if (const auto index = selection()) if (const auto* command = visible_at(*index)) return activate(command->id);
            return Result::handled;
        default: break;
        }
    }
    return edit_result(query_.handle(event));
}
CommandPaletteState::Result CommandPaletteState::handle_query_pointer(const PointerEvent& pointer) {
    if (pointer.kind == PointerEvent::Kind::cancel) { query_.set_focused(false); return Result::handled; }
    if (!open_) return Result::ignored;
    return edit_result(query_.handle(InputEvent{pointer}));
}
CommandPaletteState::Result CommandPaletteState::highlight(std::string_view id) {
    if (!open_) return Result::ignored;
    for (std::size_t index = 0; index < size(); ++index) if (const auto* command = visible_at(index); command && command->id == id && command->enabled) {
        const auto current = model_.selection().value_or(0);
        if (current == index) return Result::ignored;
        model_.move_selection(static_cast<int>(index) - static_cast<int>(current)); return Result::changed;
    }
    return Result::ignored;
}
CommandPaletteState::Result CommandPaletteState::activate(std::string_view id) {
    if (!open_) return Result::ignored;
    const auto* command = find(id);
    if (!command || !command->enabled || !visible(id)) return Result::ignored;
    const auto action = command->action; const auto dispatch = dispatch_;
    if (!dispatch || !dispatch(action)) { error_ = "Command dispatcher rejected the action"; return Result::rejected; }
    error_.clear(); close(); return Result::closed;
}
bool CommandPaletteState::dismiss_outside(const InputEvent& event) {
    const auto* pointer=std::get_if<PointerEvent>(&event);
    if(!open_ || !pointer || pointer->kind!=PointerEvent::Kind::down || pointer->button!=MouseButton::left ||
       bounds_.contains(pointer->position.x,pointer->position.y)) return false;
    close(); return true;
}
ElementAccessibilityMetadataLookup CommandPaletteElement::accessibility_lookup(std::string prefix,std::uint64_t base) const {
    const auto count=state_->commands().size();
    if(!base || count>(std::numeric_limits<std::uint64_t>::max()-4)/3 ||
       base>std::numeric_limits<std::uint64_t>::max()-4-count*3)
        throw std::invalid_argument("command palette accessibility IDs require available space");
    std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
    const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,
                       bool focusable=false,std::string value={},std::string activation={}) {
        ElementAccessibilityMetadata item;
        item.id=id; item.role=role; item.label=std::move(label); item.focusable=focusable;
        item.value=std::move(value); item.activate_action=std::move(activation);
        metadata.emplace(std::move(key),std::move(item));
    };
    add(prefix,base,AccessibilityRole::Group,"Command palette");
    add(query_id(prefix),base+1,AccessibilityRole::TextInput,"Filter commands",true,state_->query());
    metadata.at(query_id(prefix)).value_action=std::string(PaletteSetQuery::action_name);
    add(prefix+"/status",base+2,AccessibilityRole::Label,state_->error().empty()?
        std::to_string(state_->size())+" commands | Enter runs | Escape closes":state_->error());
    add(prefix+"/empty",base+3,AccessibilityRole::Label,"No matching commands");
    for(std::size_t index=0;index<count;++index) {
        const auto& command=state_->commands()[index];
        const auto row=row_id(prefix,command.id);
        const auto first=base+4+index*3;
        add(row,first,AccessibilityRole::Button,command.title,command.enabled,{},activation_name(command.id));
        add(row+"/title",first+1,AccessibilityRole::Label,command.title);
        add(row+"/shortcut",first+2,AccessibilityRole::Label,command.shortcut);
    }
    return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
        const auto found=metadata.find(element.id());
        return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
    };
}
std::optional<ElementAccessibilityMetadata> CommandPaletteElement::accessibility(
    const Element& element, std::string_view prefix, std::uint64_t accessibility_id) const {
    if (element.id() != prefix && !element.id().starts_with(std::string(prefix) + '/')) return std::nullopt;
    ElementAccessibilityMetadata metadata; metadata.id = accessibility_id;
    if (element.id() == prefix) { metadata.role = AccessibilityRole::Group; metadata.label = "Command palette"; }
    else if (element.id() == query_id(prefix)) {
        metadata.role = AccessibilityRole::TextInput; metadata.label = "Filter commands"; metadata.value = state_->query();
        metadata.focusable = true; metadata.value_action = std::string(PaletteSetQuery::action_name);
    } else {
        metadata.role = element.kind() == Element::Kind::text ? AccessibilityRole::Label : AccessibilityRole::Group;
        for (std::size_t index = 0; index < state_->size(); ++index) if (const auto* command = state_->visible_at(index); command && element.id() == row_id(prefix, command->id)) {
            metadata.role = AccessibilityRole::Button; metadata.label = command->title; metadata.focusable = command->enabled;
            metadata.activate_action = activation_name(command->id); break;
        }
    }
    return metadata;
}
std::optional<Action> CommandPaletteElement::accessibility_action(std::string_view name, const AccessibilityAction& request) const {
    if (!state_->is_open()) return std::nullopt;
    if (name == PaletteSetQuery::action_name) {
        if (const auto* change = std::get_if<AccessibilityValueChange>(&request)) return Action::of(PaletteSetQuery{change->value});
        return std::nullopt;
    }
    constexpr std::string_view prefix = "gpui.command-palette.execute/";
    if (!std::holds_alternative<AccessibilityActivate>(request) || !name.starts_with(prefix)) return std::nullopt;
    const auto id = name.substr(prefix.size()); const auto* command = state_->find(id);
    if (!command || !command->enabled || !state_->visible(id)) return std::nullopt;
    return Action(std::string(name));
}
} // namespace cx::gpui
