// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "command_palette.hpp"
#include "element_accessibility.hpp"
#include "text_field.hpp"
#include "view_context.hpp"
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {
struct PaletteCommand {
    std::string id, title;
    cx::gpui::Action action;
    std::string shortcut, context;
    bool enabled = true;
    PaletteCommand(std::string id, std::string title, cx::gpui::Action action,
                   std::string shortcut = {}, std::string context = {}, bool enabled = true)
        : id(std::move(id)), title(std::move(title)), action(std::move(action)),
          shortcut(std::move(shortcut)), context(std::move(context)), enabled(enabled) {}
};
struct PaletteLimits {
    std::size_t commands = 256, query_bytes = 128, visible_rows = 8;
};
struct PaletteStyle {
    Color background{35, 40, 50, 255}, foreground{236, 240, 248, 255};
    Color muted{145, 154, 172, 255}, selection{50, 76, 112, 255}, hover{44, 60, 84, 255};
    Color input_background{23, 28, 38, 255}, focus{121, 178, 255, 255};
    float width = 420, query_height = 36, row_height = 28, padding = 8, font_size = 14;
};
struct PaletteSetQuery {
    static constexpr std::string_view action_name = "gpui.command-palette.query";
    std::string query;
};
class CommandPaletteState {
public:
    // Acceptance is distinct from completion. A View event handler can post to
    // Dispatcher and let its owner drain jobs after View::dispatch returns.
    using Dispatch = std::function<bool(const cx::gpui::Action&)>;
    enum class Result { ignored, handled, changed, closed, rejected };
    CommandPaletteState(ViewId input_id, std::vector<PaletteCommand> commands = {},
                        PaletteStyle = {}, PaletteLimits = {});
    bool replace_commands(std::vector<PaletteCommand>);
    void set_dispatch(Dispatch dispatch) { dispatch_ = std::move(dispatch); }
    void open(std::string return_focus = {}, bool clear_query = true);
    void close();
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] const std::string& return_focus() const noexcept { return return_focus_; }
    void set_return_focus(std::string id) { return_focus_=std::move(id); }
    [[nodiscard]] const std::string& query() const noexcept { return query_.text(); }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] const PaletteStyle& style() const noexcept { return style_; }
    [[nodiscard]] const std::vector<PaletteCommand>& commands() const noexcept { return commands_; }
    [[nodiscard]] std::size_t size() const noexcept { return model_.size(); }
    [[nodiscard]] std::size_t first_visible() const noexcept;
    [[nodiscard]] std::size_t visible_count() const noexcept;
    [[nodiscard]] std::optional<std::size_t> selection() const noexcept;
    [[nodiscard]] const PaletteCommand* visible_at(std::size_t) const noexcept;
    [[nodiscard]] const PaletteCommand* find(std::string_view) const noexcept;
    [[nodiscard]] bool visible(std::string_view) const noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] TextField& field() noexcept { return query_; }
    Result set_query(std::string_view);
    Result handle(const InputEvent&);
    Result handle_query_pointer(const PointerEvent&);
    Result highlight(std::string_view);
    Result activate(std::string_view);
    void set_bounds(Rect bounds) noexcept { bounds_=detail::normalized(bounds); }
    bool dismiss_outside(const InputEvent&);
    bool take_query_focus() noexcept { return std::exchange(query_focus_,false); }
private:
    Result edit_result(TextField::Result);
    bool move(int);
    void select_first_enabled();
    PaletteStyle style_;
    PaletteLimits limits_;
    CommandPalette model_;
    TextField query_;
    std::vector<PaletteCommand> commands_;
    Dispatch dispatch_;
    bool open_ = false;
    std::uint64_t revision_ = 1;
    std::string return_focus_, error_;
    Rect bounds_{};
    bool query_focus_{};
};

class CommandPaletteElement {
public:
    explicit CommandPaletteElement(ViewId input_id, std::vector<PaletteCommand> commands = {},
                                   PaletteStyle style = {}, PaletteLimits limits = {})
        : state_(std::make_shared<CommandPaletteState>(input_id, std::move(commands), style, limits)) {}
    [[nodiscard]] const std::shared_ptr<CommandPaletteState>& state() const noexcept { return state_; }
    [[nodiscard]] bool is_open() const noexcept { return state_->is_open(); }
    void set_dispatch(CommandPaletteState::Dispatch dispatch) { state_->set_dispatch(std::move(dispatch)); }
    bool replace_commands(std::vector<PaletteCommand> commands) { return state_->replace_commands(std::move(commands)); }
    template<class Model> void open(Context<Model>& context, std::string_view id,
                                    std::string return_focus = {}, bool clear_query = true) const {
        state_->open(std::move(return_focus), clear_query);
        context.request_focus(query_id(id)); context.notify();
    }
    template<class Model> void close(Context<Model>& context) const {
        state_->close();
        if (!state_->return_focus().empty()) context.request_focus(state_->return_focus());
        context.notify();
    }
    template<class Model> bool observe_outside(Context<Model>& context,const InputEvent& event) const {
        if(!state_->dismiss_outside(event)) return false;
        context.notify(); return true;
    }
    [[nodiscard]] static std::string query_id(std::string_view prefix) { return std::string(prefix) + "/query"; }
    [[nodiscard]] std::string row_id(std::string_view prefix, std::string_view command) const {
        return std::string(prefix) + "/row/" + std::to_string(state_->revision()) + '/' + std::string(command);
    }
    // The application supplies stable nonzero accessibility IDs, as required by
    // the existing ElementAccessibilitySnapshot interface.
    [[nodiscard]] std::optional<ElementAccessibilityMetadata> accessibility(
        const Element&, std::string_view prefix, std::uint64_t accessibility_id) const;
    [[nodiscard]] std::optional<Action> accessibility_action(std::string_view name, const AccessibilityAction&) const;
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility_lookup(std::string prefix,std::uint64_t base) const;

    template<class Model> [[nodiscard]] Element render(Context<Model>& context, std::string id) const {
        const auto state = state_;
        auto root=Element::custom([](Size) { return Size{}; },
            [state](Scene&,Rect bounds) { state->set_bounds(bounds); return true; });
        root.id(id).key_context("command-palette");
        if (!state->is_open()) { root.display(false); return root; }
        if(state->take_query_focus()) context.request_focus(query_id(id));
        const auto style = state->style();
        const auto rows=std::max<std::size_t>(1,state->visible_count());
        const auto height=2*style.padding+style.query_height+static_cast<float>(rows)*style.row_height+20+
                          static_cast<float>(rows+1)*4;
        root.w(style.width).h(height).shrink(0).flex_col().items_stretch().p(style.padding).gap(4).bg(style.background).rounded(6);
        const auto focus=[state,id](const FocusEvent& event,Context<Model>& ctx) {
            if(!event.focused && state->is_open() && event.related_target!=id &&
               !event.related_target.starts_with(id+"/")) {
                state->close(); ctx.notify();
            }
        };
        root.capture_input(context.listener([state, id](Model&, const InputEvent& event, Context<Model>& ctx) {
            if (!std::holds_alternative<KeyEvent>(event) && !std::holds_alternative<TextEvent>(event) &&
                !std::holds_alternative<CompositionEvent>(event)) return;
            const auto result = state->handle(event);
            apply_result(state, result, ctx, id, true);
        }));
        auto query = Element::custom(
            [style](Size available) { return Size{std::min(style.width, detail::nonnegative_dimension(available.width)), style.query_height}; },
            [state](Scene& scene, Rect bounds) { state->field().set_bounds(bounds); return state->field().paint(scene); });
        query.id(query_id(id)).focusable().pointer_capture().h(style.query_height).shrink(0).border(1, Color{0,0,0,0})
             .focused_style(PaintStyle{}.border_color(style.focus));
        query.on_focus(context.listener([state,focus](Model&,const FocusEvent& event,Context<Model>& ctx) {
            const auto previous=state->field().focused();
            state->field().set_focused(event.focused);
            focus(event,ctx);
            if(previous!=state->field().focused()) ctx.notify();
        }));
        query.on_input(context.listener([state, id](Model&, const InputEvent& event, Context<Model>& ctx) {
            if (const auto* pointer = std::get_if<PointerEvent>(&event))
                apply_result(state, state->handle_query_pointer(*pointer), ctx, id, false);
        }));
        query.template on_action<PaletteSetQuery>(context.listener(
            [state, id](Model&, const PaletteSetQuery& request, Context<Model>& ctx) {
                const auto result = state->set_query(request.query);
                apply_result(state, result, ctx, id, false);
                if (result == CommandPaletteState::Result::rejected) ctx.propagate();
            }));
        root.child(std::move(query));
        const auto first = state->first_visible(), count = state->visible_count();
        for (std::size_t index = first; index < first + count; ++index) {
            const auto* command = state->visible_at(index); if (!command) continue;
            const auto command_id = command->id;
            const auto generation = state->revision();
            const auto row_name = row_id(id, command_id);
            auto row = div(); row.id(row_name).h(style.row_height).shrink(0).flex_row().items_center().px(8).gap(8)
                .enabled(command->enabled).bg(state->selection() == index ? style.selection : style.background)
                .hover(PaintStyle{}.bg(style.hover)).focused_style(PaintStyle{}.bg(style.selection));
            const auto activate = [state, id, command_id, generation](Model&, const ClickEvent& click, Context<Model>& ctx) {
                if(click.button!=MouseButton::left) return;
                if (state->revision() != generation) { ctx.stop_propagation(); ctx.prevent_default(); return; }
                apply_result(state, state->activate(command_id), ctx, id, false);
            };
            row.on_click(context.listener(activate));
            row.on_focus(context.listener([state,command_id,generation,focus](Model&,const FocusEvent& event,Context<Model>& ctx) {
                if(event.focused && state->revision()==generation) {
                    state->field().set_focused(false);
                    if(state->highlight(command_id)==CommandPaletteState::Result::changed) ctx.notify();
                } else if(!event.focused) focus(event,ctx);
            }));
            row.on_action(activation_name(command_id), context.listener(
                [state, id, command_id, generation](Model&, const Action&, Context<Model>& ctx) {
                    if (state->revision() != generation) { ctx.propagate(); return; }
                    const auto result = state->activate(command_id);
                    apply_result(state, result, ctx, id, false);
                    if (result == CommandPaletteState::Result::rejected) ctx.propagate();
                }));
            row.on_input(context.listener([state, id, command_id](Model&, const InputEvent& event, Context<Model>& ctx) {
                if (const auto* pointer = std::get_if<PointerEvent>(&event); pointer && pointer->kind == PointerEvent::Kind::move)
                    apply_result(state, state->highlight(command_id), ctx, id, false);
            }));
            row.child(text(command->title).id(row_name + "/title").grow().text_color(command->enabled ? style.foreground : style.muted).text_size(style.font_size));
            row.child(text(command->shortcut).id(row_name + "/shortcut").text_color(style.muted).text_size(style.font_size - 1));
            root.child(std::move(row));
        }
        if (!state->size()) root.child(text("No matching commands").id(id + "/empty").h(style.row_height).shrink(0).text_color(style.muted));
        root.child(text(state->error().empty() ? std::to_string(state->size()) + " commands | Enter runs | Escape closes" : state->error())
            .id(id + "/status").h(20).shrink(0).text_size(11).text_color(style.muted));
        return root;
    }
private:
    static std::string activation_name(std::string_view command) { return "gpui.command-palette.execute/" + std::string(command); }
    template<class Model> static void apply_result(const std::shared_ptr<CommandPaletteState>& state,
        CommandPaletteState::Result result, Context<Model>& context, std::string_view id, bool prevent_default) {
        if (result == CommandPaletteState::Result::ignored) { context.propagate(); return; }
        context.notify();
        if (result == CommandPaletteState::Result::closed) {
            if (!state->return_focus().empty()) context.request_focus(state->return_focus());
        } else if (state->is_open()) context.request_focus(query_id(id));
        context.stop_propagation();
        if (prevent_default) context.prevent_default();
    }
    std::shared_ptr<CommandPaletteState> state_;
};
} // namespace cx::gpui
