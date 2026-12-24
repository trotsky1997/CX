#pragma once

#include "split_view.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <charconv>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::gpui {

// A pane owns its Element value or render closure. Own_view additionally keeps
// the supplied content model alive while its pane is collapsed/inactive.
class SplitPane {
public:
    using Content=std::function<Element()>;
    explicit SplitPane(std::string label={},Element content=Element{})
        :label_(std::move(label)),content_([content=std::move(content)] { return content; }) {}
    SplitPane(std::string label,Content content):label_(std::move(label)),content_(std::move(content)) {
        if(!content_) throw std::invalid_argument("split pane renderer is required");
    }
    template<class T,class Function> requires std::invocable<Function&,T&>
    [[nodiscard]] static SplitPane own_view(std::string label,std::shared_ptr<T> view,Function render) {
        if(!view) throw std::invalid_argument("split pane content view is required");
        return SplitPane(std::move(label),[view=std::move(view),render=std::move(render)]() mutable -> Element {
            return std::invoke(render,*view);
        });
    }
    template<class T>
    [[nodiscard]] static SplitPane own_view(std::string label,std::shared_ptr<T> view) {
        return own_view(std::move(label),std::move(view),[](T& value)->Element { return value.render(); });
    }
    [[nodiscard]] Element render() const { return content_(); }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }
private:
    std::string label_;
    Content content_;
};

struct SplitViewChanged {
    enum class Kind { layout, resize, orientation, minima, collapse, drag_begin, drag_end, content };
    Kind kind{};
    float first_extent{};
    Axis axis{};
    bool collapsed{},dragging{};
};
struct SplitViewSetExtent {
    static constexpr std::string_view action_name="gpui.split.extent";
    float pixels{};
};
struct SplitViewAdjust {
    static constexpr std::string_view action_name="gpui.split.adjust";
    float delta{};
};
struct SplitViewToggleFirst {
    static constexpr std::string_view action_name="gpui.split.toggle-first";
};
[[nodiscard]] inline std::string split_view_divider_id(std::string_view key) {
    return std::string(key)+"/divider";
}
[[nodiscard]] inline std::string split_view_pane_id(std::string_view key,bool first) {
    return std::string(key)+(first?"/first":"/second");
}

// UI-thread state for the existing two-pane geometry model. Rendering and
// interaction both use SplitView's own bounds/clamping/drag methods.
class SplitViewState {
public:
    SplitViewState(SplitPane first=SplitPane("First pane"),SplitPane second=SplitPane("Second pane"),
                   SplitView model={})
        :first_(std::move(first)),second_(std::move(second)),model_(model) {
        require_dimension(model_.first_extent,false); require_dimension(model_.first_min,false);
        require_dimension(model_.second_min,false); require_dimension(model_.divider_width,true);
        require_dimension(model_.restore_extent,false);
        if(model_.axis!=Axis::horizontal && model_.axis!=Axis::vertical)
            throw std::invalid_argument("split view axis is invalid");
        model_.end_drag();
    }
    [[nodiscard]] const SplitView& model() const noexcept { return model_; }
    [[nodiscard]] const SplitPane& first() const noexcept { return first_; }
    [[nodiscard]] const SplitPane& second() const noexcept { return second_; }
    [[nodiscard]] Rect bounds() const noexcept { return bounds_; }
    [[nodiscard]] bool has_layout() const noexcept { return laid_out_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const SplitViewChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] Rect first_bounds() const noexcept { return model_.first_bounds(bounds_); }
    [[nodiscard]] Rect second_bounds() const noexcept { return model_.second_bounds(bounds_); }
    [[nodiscard]] Rect divider_bounds() const noexcept { return model_.divider_bounds(bounds_); }
    [[nodiscard]] float extent() const noexcept {
        if(!laid_out_) return model_.first_collapsed?0:model_.first_extent;
        const auto first=first_bounds();
        return model_.axis==Axis::horizontal?first.width:first.height;
    }
    bool layout(Rect bounds) {
        bounds=detail::normalized(bounds);
        if(laid_out_ && bounds.x==bounds_.x && bounds.y==bounds_.y &&
           bounds.width==bounds_.width && bounds.height==bounds_.height) return false;
        bounds_=bounds; laid_out_=true;
        if(!model_.first_collapsed) model_.set_extent(model_.first_extent,bounds_);
        emit(SplitViewChanged::Kind::layout); return true;
    }
    bool set_extent(float pixels) {
        if(!std::isfinite(pixels) || pixels<0) return false;
        const auto before=extent();
        const bool collapsed=model_.first_collapsed;
        model_.first_collapsed=false;
        if(laid_out_) model_.set_extent(pixels,bounds_);
        else model_.first_extent=pixels;
        if(before!=extent() || collapsed) emit(SplitViewChanged::Kind::resize);
        return true;
    }
    bool adjust(float delta) {
        if(!std::isfinite(delta)) return false;
        const auto requested=std::max(0.0,static_cast<double>(extent())+delta);
        return set_extent(static_cast<float>(std::min(requested,static_cast<double>(std::numeric_limits<float>::max()))));
    }
    bool set_axis(Axis axis) {
        if(axis!=Axis::horizontal && axis!=Axis::vertical) return false;
        if(model_.axis==axis) return true;
        model_.end_drag(); model_.axis=axis;
        if(laid_out_ && !model_.first_collapsed) model_.set_extent(model_.first_extent,bounds_);
        emit(SplitViewChanged::Kind::orientation); return true;
    }
    bool set_minimums(float first,float second) {
        if(!std::isfinite(first) || !std::isfinite(second) || first<0 || second<0) return false;
        if(model_.first_min==first && model_.second_min==second) return true;
        model_.first_min=first; model_.second_min=second;
        if(laid_out_ && !model_.first_collapsed) model_.set_extent(model_.first_extent,bounds_);
        emit(SplitViewChanged::Kind::minima); return true;
    }
    bool set_divider_width(float width) {
        if(!std::isfinite(width) || width<=0) return false;
        if(model_.divider_width==width) return true;
        model_.divider_width=width;
        if(laid_out_ && !model_.first_collapsed) model_.set_extent(model_.first_extent,bounds_);
        emit(SplitViewChanged::Kind::layout); return true;
    }
    bool collapse_first() {
        if(model_.first_collapsed) return true;
        model_.end_drag(); model_.collapse_first(bounds_);
        emit(SplitViewChanged::Kind::collapse); return true;
    }
    bool restore_first() {
        if(!model_.first_collapsed) return true;
        if(laid_out_) model_.restore_first(bounds_);
        else { model_.first_collapsed=false; model_.first_extent=model_.restore_extent; }
        emit(SplitViewChanged::Kind::collapse); return true;
    }
    bool toggle_first() { return model_.first_collapsed?restore_first():collapse_first(); }
    void set_first(SplitPane pane) { first_=std::move(pane); emit(SplitViewChanged::Kind::content); }
    void set_second(SplitPane pane) { second_=std::move(pane); emit(SplitViewChanged::Kind::content); }
    bool begin_drag(Point point) {
        if(!std::isfinite(point.x) || !std::isfinite(point.y) ||
           !laid_out_ || !model_.begin_drag(bounds_,point)) return false;
        emit(SplitViewChanged::Kind::drag_begin); return true;
    }
    bool drag_to(Point point) {
        if(!model_.dragging || !std::isfinite(point.x) || !std::isfinite(point.y)) return false;
        const auto before=extent();
        const bool collapsed=model_.first_collapsed;
        if(collapsed) {
            const auto coordinate=model_.axis==Axis::horizontal?point.x:point.y;
            const auto start=model_.axis==Axis::horizontal?bounds_.x:bounds_.y;
            if(coordinate-start-model_.drag_offset<=0) return true;
            model_.first_collapsed=false;
        }
        model_.drag_to(bounds_,point);
        if(before!=extent() || collapsed) emit(SplitViewChanged::Kind::resize);
        return true;
    }
    bool end_drag() {
        if(!model_.dragging) return false;
        model_.end_drag(); emit(SplitViewChanged::Kind::drag_end); return true;
    }
    void on_changed(std::function<void(const SplitViewChanged&)> listener) { observer_=std::move(listener); }
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }
private:
    static void require_dimension(float value,bool positive) {
        if(!std::isfinite(value) || value<0 || (positive && value==0))
            throw std::invalid_argument("split view dimensions must be finite and nonnegative");
    }
    void emit(SplitViewChanged::Kind kind) {
        if(++revision_==0) ++revision_;
        event_={kind,extent(),model_.axis,model_.first_collapsed,model_.dragging};
        const auto observer=observer_; const auto repaint=repaint_;
        if(observer) observer(event_);
        if(repaint) repaint();
    }
    SplitPane first_,second_;
    SplitView model_;
    Rect bounds_{};
    bool laid_out_{};
    std::uint64_t revision_{1};
    SplitViewChanged event_{};
    std::function<void(const SplitViewChanged&)> observer_;
    std::function<void()> repaint_;
};

struct SplitPaneStyle {
    float keyboard_step{8};
    Color first_background{rgb(0x202731)};
    Color second_background{rgb(0x181e26)};
    Color divider{rgb(0x465466)};
    Color hover{rgb(0x687e99)};
    Color active{rgb(0x86b8f8)};
    Color focus{rgb(0xb0d0ff)};
    bool collapsible_first{true};
    std::string divider_label{"Pane divider"};
};

[[nodiscard]] inline std::optional<Action> split_view_accessibility_action(
    std::string_view name,const AccessibilityAction& request) {
    if(name==SplitViewToggleFirst::action_name && std::holds_alternative<AccessibilityActivate>(request))
        return Action::of(SplitViewToggleFirst{});
    const auto* value=std::get_if<AccessibilityValueChange>(&request);
    if(name!=SplitViewSetExtent::action_name || !value || value->value.empty()) return std::nullopt;
    float pixels{};
    const auto parsed=std::from_chars(value->value.data(),value->value.data()+value->value.size(),pixels,
                                      std::chars_format::general);
    if(parsed.ec!=std::errc{} || parsed.ptr!=value->value.data()+value->value.size() ||
       !std::isfinite(pixels) || pixels<0) return std::nullopt;
    return Action::of(SplitViewSetExtent{pixels});
}

class SplitViewElement : public Styled<SplitViewElement> {
public:
    using ChangeListener=std::function<void(const SplitViewChanged&,EventContext&)>;
    SplitViewElement(std::string key,std::shared_ptr<SplitViewState> state,SplitPaneStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("split view requires a key and owned state");
        if(!std::isfinite(options_.keyboard_step) || options_.keyboard_step<=0)
            throw std::invalid_argument("split keyboard step must be finite and positive");
        style_.width=percent(100); style_.height=percent(100);
    }
    SplitViewElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    SplitViewElement& first_content(SplitPane::Content render) { first_=std::move(render); return *this; }
    SplitViewElement& second_content(SplitPane::Content render) { second_=std::move(render); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& context) {
            const auto before=state->revision();
            if(!function()) return false;
            if(before!=state->revision() && listener) listener(state->last_change(),context);
            return true;
        };
        auto root=Element::custom([](Size) { return Size{}; },
            [state,operate](Scene&,Rect bounds) {
                EventContext context;
                (void)operate([&] { return state->layout(bounds); },context);
                return true;
            });
        root.id(key_).style(style_).gap(0).key_context("SplitView");
        const bool horizontal=state->model().axis==Axis::horizontal;
        if(horizontal) root.flex_row(); else root.flex_col();
        auto first=div().id(split_view_pane_id(key_,true)).flex_col().shrink(0)
            .display(!state->model().first_collapsed).bg(options_.first_background);
        auto second=div().id(split_view_pane_id(key_,false)).flex_col().shrink(0)
            .bg(options_.second_background);
        auto divider=div().id(split_view_divider_id(key_)).shrink(0).focusable().pointer_capture()
            .bg(options_.divider).hover(PaintStyle{}.bg(options_.hover))
            .active_style(PaintStyle{}.bg(options_.active)).focused_style(PaintStyle{}.bg(options_.focus));
        const auto first_size=state->extent();
        const auto divider_bounds=state->divider_bounds();
        const auto divider_size=state->has_layout()?(horizontal?divider_bounds.width:divider_bounds.height):
            state->model().divider_width;
        if(horizontal) {
            first.w(first_size).h_full(); divider.w(divider_size).h_full();
            if(state->has_layout()) second.w(state->second_bounds().width).h_full();
            else second.w(0).h_full().grow();
        } else {
            first.h(first_size).w_full(); divider.h(divider_size).w_full();
            if(state->has_layout()) second.h(state->second_bounds().height).w_full();
            else second.h(0).w_full().grow();
        }
        const auto add_content=[&](Element& pane,bool is_first) {
            const auto& override=is_first?first_:second_;
            auto content=override?override():(is_first?state->first().render():state->second().render());
            if(content.id().empty()) content.id(split_view_pane_id(key_,is_first)+"/content");
            pane.child(std::move(content));
        };
        if(!state->model().first_collapsed) add_content(first,true);
        add_content(second,false);
        divider.on_input([state,operate,options=options_](const InputEvent& event,EventContext& context) {
            if(const auto* pointer=std::get_if<PointerEvent>(&event)) {
                bool handled=false;
                if(pointer->kind==PointerEvent::Kind::down && pointer->button==MouseButton::left)
                    handled=operate([&] { return state->begin_drag(pointer->position); },context);
                else if(pointer->kind==PointerEvent::Kind::move && state->model().dragging)
                    handled=operate([&] { return state->drag_to(pointer->position); },context);
                else if(pointer->kind==PointerEvent::Kind::up && pointer->button==MouseButton::left &&
                        state->model().dragging) {
                    (void)operate([&] { return state->drag_to(pointer->position); },context);
                    handled=operate([&] { return state->end_drag(); },context);
                } else if(pointer->kind==PointerEvent::Kind::cancel)
                    handled=operate([&] { return state->end_drag(); },context);
                // Keep the normal explicit pointer capture/focus defaults.
                if(handled) context.stop_propagation();
                return;
            }
            const auto* key=std::get_if<KeyEvent>(&event);
            const auto shift=static_cast<std::uint8_t>(Modifier::shift);
            if(!key || !key->pressed || (key->modifiers!=0 && key->modifiers!=shift)) return;
            const bool horizontal=state->model().axis==Axis::horizontal;
            const float step=options.keyboard_step*(key->modifiers==shift?4.0f:1.0f);
            bool handled=false;
            if((horizontal && key->key==Key::left) || (!horizontal && key->key==Key::up))
                handled=operate([&] { return state->adjust(-step); },context);
            else if((horizontal && key->key==Key::right) || (!horizontal && key->key==Key::down))
                handled=operate([&] { return state->adjust(step); },context);
            else if(key->key==Key::home)
                handled=operate([&] { return state->set_extent(0); },context);
            else if(key->key==Key::end)
                handled=operate([&] { return state->set_extent(state->model().available_extent(state->bounds())); },context);
            else if(options.collapsible_first && !key->repeat &&
                    (key->key==Key::enter || key->key==Key::space))
                handled=operate([&] { return state->toggle_first(); },context);
            if(handled) { context.prevent_default(); context.stop_propagation(); }
        });
        root.on_action<SplitViewSetExtent>([state,operate](const SplitViewSetExtent& action,EventContext& context) {
            if(!operate([&] { return state->set_extent(action.pixels); },context)) context.propagate();
        });
        root.on_action<SplitViewAdjust>([state,operate](const SplitViewAdjust& action,EventContext& context) {
            if(!operate([&] { return state->adjust(action.delta); },context)) context.propagate();
        });
        root.on_action<SplitViewToggleFirst>([state,operate,allowed=options_.collapsible_first]
            (const SplitViewToggleFirst&,EventContext& context) {
                if(!allowed || !operate([&] { return state->toggle_first(); },context)) context.propagate();
            });
        root.child(std::move(first)).child(std::move(divider)).child(std::move(second));
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-5)
            throw std::invalid_argument("split accessibility IDs require available space");
        const auto first_label=state_->first().label().empty()?"First pane":state_->first().label();
        const auto second_label=state_->second().label().empty()?"Second pane":state_->second().label();
        ElementAccessibilityMetadata divider;
        divider.id=base+2; divider.role=AccessibilityRole::Splitter; divider.focusable=true;
        divider.label=options_.divider_label+
            (state_->model().axis==Axis::horizontal?" (vertical divider)":" (horizontal divider)");
        divider.value=std::to_string(state_->extent());
        divider.value_action=std::string(SplitViewSetExtent::action_name);
        if(options_.collapsible_first) divider.activate_action=std::string(SplitViewToggleFirst::action_name);
        return [key=key_,base,first_label,second_label,divider=std::move(divider),fallback=std::move(fallback)]
            (const Element& element)->std::optional<ElementAccessibilityMetadata> {
                if(element.id()==split_view_divider_id(key)) return divider;
                ElementAccessibilityMetadata info;
                if(element.id()==key) { info.id=base; info.label="Split panes"; }
                else if(element.id()==split_view_pane_id(key,true)) { info.id=base+1; info.label=first_label; }
                else if(element.id()==split_view_pane_id(key,false)) { info.id=base+3; info.label=second_label; }
                else if(element.id()==split_view_pane_id(key,true)+"/content") {
                    info.id=base+4; info.label=element.kind()==Element::Kind::text?element.text_value():first_label;
                } else if(element.id()==split_view_pane_id(key,false)+"/content") {
                    info.id=base+5; info.label=element.kind()==Element::Kind::text?element.text_value():second_label;
                } else return fallback?fallback(element):std::nullopt;
                info.role=element.kind()==Element::Kind::text?AccessibilityRole::Label:AccessibilityRole::Group;
                return info;
            };
    }
private:
    std::string key_;
    std::shared_ptr<SplitViewState> state_;
    SplitPaneStyle options_;
    ChangeListener listener_;
    SplitPane::Content first_,second_;
};

[[nodiscard]] inline Element split_view_element(std::string key,std::shared_ptr<SplitViewState> state,
                                                  SplitPaneStyle options={}) {
    return SplitViewElement(std::move(key),std::move(state),std::move(options)).render();
}

class SplitPaneView : public Styled<SplitPaneView> {
public:
    SplitPaneView(std::string key,std::shared_ptr<SplitViewState> state,SplitPaneStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)SplitViewElement(key_,state_,options_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<SplitViewState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<SplitPaneView>& context) {
        auto component=SplitViewElement(key_,state_,options_);
        component.style(style_);
        component.on_changed(context.listener(
            [](SplitPaneView& self,const SplitViewChanged& event,Context<SplitPaneView>& cx) {
                if(event.kind==SplitViewChanged::Kind::collapse || event.kind==SplitViewChanged::Kind::content)
                    cx.request_focus(split_view_divider_id(self.key_));
                cx.notify();
            }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        return SplitViewElement(key_,state_,options_).accessibility(base,std::move(fallback));
    }
private:
    std::string key_;
    std::shared_ptr<SplitViewState> state_;
    SplitPaneStyle options_;
};

} // namespace cx::gpui
