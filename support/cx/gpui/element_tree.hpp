#pragma once
#include "element.hpp"
#include "entities.hpp"
#include "text_layout.hpp"
#include "focus_scope.hpp"
#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <unordered_map>

namespace cx::gpui {

// One built tree owns its callbacks and elements. Persistent application state
// belongs to View<T>; replacing this tree does not diff a virtual DOM.
class ElementTree {
public:
    struct FocusScopeState { std::vector<std::string> order; std::string previous; };
    struct InteractionState {
        std::string focused, pressed;
        std::optional<Point> pointer;
        bool explicit_pointer_capture{};
        std::vector<FocusScopeState> focus_scopes;
    };
    explicit ElementTree(Element root, std::size_t maximum_nodes = 65536,
                         std::size_t maximum_depth = 256)
        : root_(std::move(root)), entities_(maximum_nodes), maximum_depth_(maximum_depth) {
        flatten(root_, 0, "0", 0, true, true, 14, 19.6f);
    }
    ElementTree(const ElementTree&) = delete;
    ElementTree& operator=(const ElementTree&) = delete;
    ElementTree(ElementTree&&) = delete;
    ElementTree& operator=(ElementTree&&) = delete;

    void arrange(Rect viewport) {
        const auto previous_focus=focus_.focused();
        viewport_ = detail::normalized(viewport);
        arrange_node(0, viewport_, viewport_);
        std::vector<FocusManager::View> focusable;
        for (const auto& node : nodes_)
            if (node.visible && node.enabled && (node.element->focusable_ || node.element->pointer_capture_))
                focusable.push_back({node.entity, node.element->focusable_});
        focus_.set_views(std::move(focusable));
        notify_focus(previous_focus,focus_.focused());
        paint_dirty_ = true;
    }
    [[nodiscard]] bool paint(Scene& destination, std::string& error) const {
        error.clear();
        if (!destination.complete()) { error = "declarative paint requires a balanced destination scene"; return false; }
        Scene candidate(destination);
        try {
            if (!paint_node(0, candidate, Color{0,0,0,255}) || !candidate.complete()) {
                error = "declarative scene command capacity exceeded or custom paint failed"; return false;
            }
        } catch (const std::exception& exception) { error = exception.what(); return false; }
        destination = std::move(candidate);
        return true;
    }
    [[nodiscard]] bool focus(std::string_view id) {
        const auto found = ids_.find(std::string(id));
        if (found == ids_.end() || !change_focus(nodes_[found->second].entity)) return false;
        paint_dirty_ = true; return true;
    }
    void blur(std::string related_target={}) {
        const auto previous=focus_.focused();
        focus_.blur();
        notify_focus(previous,0,related_target);
        if(previous) paint_dirty_=true;
    }
    // Modal traversal is declared by stable element IDs in the normal view.
    void push_focus_scope(std::vector<std::string> order, std::string_view initial = {}) {
        const auto previous=focus_.focused();
        scope_states_.push_back({order,focused_id()});
        std::vector<ViewId> ids;
        for(const auto& name:order) {
            const auto node=ids_.find(name);
            if(node!=ids_.end()) ids.push_back(nodes_[node->second].entity);
        }
        ViewId first{};
        const auto selected=ids_.find(std::string(initial));
        if(selected!=ids_.end()) first=nodes_[selected->second].entity;
        focus_.push_scope(std::move(ids),first);
        notify_focus(previous,focus_.focused());
        paint_dirty_=true;
    }
    bool pop_focus_scope() {
        if(scope_states_.empty())return false;
        const auto previous=focus_.focused();
        if(!focus_.pop_scope())return false;
        scope_states_.pop_back();
        notify_focus(previous,focus_.focused());
        paint_dirty_=true;
        return true;
    }
    [[nodiscard]] std::string focused_id() const {
        const auto index = index_of(focus_.focused());
        return index ? nodes_[*index].element->id_ : std::string{};
    }
    [[nodiscard]] InteractionState interaction() const {
        const auto pressed = index_of(pressed_);
        return {focused_id(),pressed ? nodes_[*pressed].element->id_ : std::string{},last_pointer_,
                pressed && nodes_[*pressed].element->pointer_capture_,scope_states_};
    }
    void restore_interaction(const InteractionState& state) {
        while(!scope_states_.empty()) (void)pop_focus_scope();
        for(const auto& scope:state.focus_scopes) {
            if(!scope.previous.empty()) (void)focus(scope.previous);
            push_focus_scope(scope.order);
        }
        if (!state.focused.empty()) (void)focus(state.focused);
        if (!state.pressed.empty()) {
            const auto found = ids_.find(state.pressed);
            if (found != ids_.end()) {
                const auto& node = nodes_[found->second];
                const bool compatible = state.explicit_pointer_capture ? node.element->pointer_capture_ : !node.element->clicks_.empty();
                if (node.visible && node.enabled && compatible && focus_.capture(node.entity)) pressed_ = node.entity;
            }
        }
        update_hover(state.pointer);
    }
    [[nodiscard]] std::optional<Rect> bounds(std::string_view id) const {
        const auto found = ids_.find(std::string(id));
        return found == ids_.end() ? std::nullopt : std::optional<Rect>(nodes_[found->second].bounds);
    }
    [[nodiscard]] std::optional<Rect> clipped_bounds(std::string_view id) const {
        const auto found = ids_.find(std::string(id));
        return found == ids_.end() ? std::nullopt : std::optional<Rect>(nodes_[found->second].clip);
    }
    [[nodiscard]] const EntityTree& entities() const noexcept { return entities_; }
    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }
    // Borrow the actual structure retained by this laid-out tree.
    [[nodiscard]] const Element& root() const noexcept { return root_; }
    [[nodiscard]] bool paint_dirty() const noexcept { return paint_dirty_; }
    void acknowledge_paint() noexcept { paint_dirty_ = false; }
    void bind_keys(std::vector<KeyBinding> values) { bindings_ = std::move(values); }
    void on_global_action(std::string name, ActionListener listener) {
        globals_.push_back({std::move(name), std::move(listener)});
    }
    void cancel_pointer() {
        const auto previous = index_of(focus_.captured());
        pressed_ = 0; focus_.release_capture();
        last_pointer_.reset();
        for (auto& node : nodes_) node.hovered = false;
        paint_dirty_ = true;
        if (previous && nodes_[*previous].element->pointer_capture_)
            (void)route_input(InputEvent{PointerEvent{PointerEvent::Kind::cancel}}, *previous);
    }
    [[nodiscard]] DispatchResult dispatch_action(const Action& action) {
        const auto target = index_of(focus_.focused()).value_or(0);
        const auto path = path_to(target);
        EventContext context;
        for (const auto phase : {DispatchPhase::capture, DispatchPhase::bubble}) {
            auto ordered = path;
            if (phase == DispatchPhase::bubble) std::reverse(ordered.begin(), ordered.end());
            for (const auto index : ordered) {
                const auto& node = nodes_[index];
                if (!node.visible || !node.enabled) continue;
                for (const auto& handler : node.element->actions_) {
                    if (handler.phase != phase || handler.name != action.name || !handler.listener ||
                        (handler.type != typeid(void) && handler.type != std::type_index(action.payload.type()))) continue;
                    context.begin_listener(phase, phase == DispatchPhase::bubble);
                    handler.listener(action, context);
                    if (context.stopped()) return {context.handled(), context.default_prevented()};
                }
            }
        }
        for (const auto& [name,listener] : globals_) {
            if (name != action.name || !listener) continue;
            context.begin_listener(DispatchPhase::bubble, true); listener(action, context);
            if (context.stopped()) return {context.handled(), context.default_prevented()};
        }
        return {false, context.default_prevented()};
    }
    [[nodiscard]] DispatchResult dispatch(const InputEvent& event) {
        if (const auto* pointer = std::get_if<PointerEvent>(&event)) return dispatch_pointer(*pointer);
        const auto target = index_of(focus_.focused()).value_or(0);
        auto result = route_input(event, target);
        const auto* key = std::get_if<KeyEvent>(&event);
        if (!key || !key->pressed || result.handled || result.default_prevented) return result;
        auto action_result = dispatch_bindings(*key);
        if (action_result.handled || action_result.default_prevented) return action_result;
        if (key->key == Key::tab && (key->modifiers & ~static_cast<std::uint8_t>(Modifier::shift)) == 0) {
            const auto previous=focus_.focused();
            result.handled = focus_.traverse((key->modifiers & static_cast<std::uint8_t>(Modifier::shift)) != 0);
            notify_focus(previous,focus_.focused());
            paint_dirty_ = result.handled || paint_dirty_;
        } else if (!key->repeat && key->modifiers == 0 && (key->key == Key::space || key->key == Key::enter)) {
            if (const auto focused = index_of(focus_.focused())) {
                const auto& b = nodes_[*focused].bounds;
                result = route_click(*focused, ClickEvent{{b.x+b.width/2,b.y+b.height/2},MouseButton::left});
            }
        }
        return result;
    }
private:
    bool change_focus(EntityId id) {
        const auto previous=focus_.focused();
        if(!focus_.focus(id)) return false;
        notify_focus(previous,focus_.focused());
        return true;
    }
    void notify_focus(EntityId previous,EntityId current,std::string_view transferred_target={}) {
        if(previous==current) return;
        const auto notify=[&](EntityId id,bool focused) {
            const auto index=index_of(id);
            if(!index) return;
            const auto related=index_of(focused?previous:current);
            const std::string target=!focused && !transferred_target.empty()?std::string(transferred_target):
                related?nodes_[*related].element->id_:std::string{};
            for(const auto& listener:nodes_[*index].element->focuses_) if(listener) {
                EventContext context;
                context.begin_listener(DispatchPhase::bubble,false);
                listener(FocusEvent{focused,target},context);
            }
        };
        notify(previous,false);
        notify(current,true);
    }
    struct Node {
        const Element* element{};
        EntityId entity{};
        std::size_t parent{};
        std::vector<std::size_t> children;
        Rect bounds{}, clip{};
        float font_size{14}, line_height{19.6f};
        bool visible{true}, enabled{true}, hovered{};
    };
    void flatten(const Element& element, EntityId parent, const std::string& path,
                 std::size_t depth, bool visible, bool enabled, float font_size, float line_height) {
        if (depth > maximum_depth_) throw std::length_error("declarative element depth exceeded at " + path);
        const auto created = entities_.create(parent);
        if (!created) throw std::length_error("declarative element capacity exceeded");
        if ((!element.clicks_.empty() || element.pointer_capture_) && element.id_.empty())
            throw std::invalid_argument("click handlers and pointer capture require an explicit element id at " + path);
        const auto index = nodes_.size();
        if (!element.id_.empty() && !ids_.emplace(element.id_, index).second)
            throw std::invalid_argument("duplicate declarative element id: " + element.id_ + " at " + path);
        const auto& style = element.style();
        font_size = style.font_size.value_or(font_size);
        line_height = style.line_height.value_or(style.font_size ? font_size * 1.4f : line_height);
        const auto parent_index = parent == 0 ? 0 : static_cast<std::size_t>(parent - 1);
        nodes_.push_back({&element,*created,parent_index,{}, {},{},font_size,line_height,
                          visible && style.visible && style.display, enabled && style.enabled,false});
        if (!entities_.set_visible(*created, nodes_.back().visible) || !entities_.set_enabled(*created, nodes_.back().enabled))
            throw std::logic_error("new declarative entity was not retained");
        for (std::size_t i = 0; i < element.children_.size(); ++i) {
            nodes_[index].children.push_back(nodes_.size());
            flatten(element.children_[i], *created, path + "." + std::to_string(i), depth+1,
                    nodes_[index].visible, nodes_[index].enabled, font_size, line_height);
        }
    }
    static Insets edges(const Style& style) {
        return {style.padding.top+style.border_width, style.padding.right+style.border_width,
                style.padding.bottom+style.border_width, style.padding.left+style.border_width};
    }
    static Size add_edges(Size size, Insets e) { return {size.width+e.left+e.right,size.height+e.top+e.bottom}; }
    Size measure(std::size_t index, Size available) const {
        const auto& node = nodes_[index]; const auto& element = *node.element; const auto& style = element.style();
        if (!style.display) return {};
        const auto padding = edges(style);
        Size content{};
        const Size inner{std::max(0.0f,available.width-padding.left-padding.right),std::max(0.0f,available.height-padding.top-padding.bottom)};
        if (element.kind_ == Element::Kind::text) {
            const TextLayout lines(element.text_);
            for (const auto& row : lines.rows()) content.width = std::max(content.width, float(row.cells)*node.font_size*0.6f);
            content.height = float(lines.rows().size())*node.line_height;
        } else if (element.kind_ == Element::Kind::image) content = element.intrinsic_;
        else if (element.kind_ == Element::Kind::custom && element.measure_) content = element.measure_(inner);
        std::size_t displayed = 0;
        for (const auto child : node.children) {
            const auto& child_style = nodes_[child].element->style(); if (!child_style.display) continue;
            const auto size = add_edges(measure(child, inner), child_style.margin);
            if (style.axis == Axis::horizontal) { content.width += size.width; content.height = std::max(content.height,size.height); }
            else { content.height += size.height; content.width = std::max(content.width,size.width); }
            ++displayed;
        }
        if (displayed > 1) {
            if (style.axis == Axis::horizontal) content.width += style.gap*float(displayed-1);
            else content.height += style.gap*float(displayed-1);
        }
        auto wanted = add_edges(content, padding);
        wanted.width = style.width.resolve(available.width).value_or(wanted.width);
        wanted.height = style.height.resolve(available.height).value_or(wanted.height);
        return Constraints{style.minimum,style.maximum}.clamp(wanted);
    }
    void arrange_node(std::size_t index, Rect bounds, Rect parent_clip) {
        const auto& translation=nodes_[index].element->style().translation;
        bounds.x+=detail::finite_or_zero(translation.x);
        bounds.y+=detail::finite_or_zero(translation.y);
        auto& node = nodes_[index]; node.bounds = detail::normalized(bounds); node.clip = intersect(parent_clip,node.bounds);
        if (!entities_.set_bounds(node.entity,node.clip)) throw std::logic_error("declarative layout entity is absent");
        const auto& style = node.element->style();
        const auto content = inset(node.bounds,edges(style));
        std::vector<LayoutItem> items; std::vector<std::size_t> children;
        for (const auto child : node.children) {
            const auto& child_style = nodes_[child].element->style();
            if (!child_style.display) { arrange_node(child,{content.x,content.y,0,0},node.clip); continue; }
            auto cross = child_style.self.value_or(style.items);
            if (!child_style.self && cross == Alignment::stretch &&
                (style.axis == Axis::horizontal ? child_style.height.unit : child_style.width.unit) != Length::Unit::automatic)
                cross = Alignment::start;
            items.push_back({add_edges(measure(child,{content.width,content.height}),child_style.margin),
                add_edges(child_style.minimum,child_style.margin),add_edges(child_style.maximum,child_style.margin),
                child_style.grow,child_style.shrink,cross});
            children.push_back(child);
        }
        LayoutOptions options; options.axis = style.axis; options.padding = edges(style); options.gap = style.gap;
        if (style.justify == Justify::center) options.main = Alignment::center;
        else if (style.justify == Justify::end) options.main = Alignment::end;
        auto rectangles = layout(node.bounds,items,options);
        if (!rectangles.empty() && (style.justify == Justify::space_between || style.justify == Justify::space_around || style.justify == Justify::space_evenly)) {
            float used = style.gap*float(rectangles.size()-1);
            for (const auto& rectangle : rectangles) used += style.axis == Axis::horizontal ? rectangle.width : rectangle.height;
            const float free = std::max(0.0f,(style.axis == Axis::horizontal ? content.width : content.height)-used);
            float step = 0, offset = 0;
            if (style.justify == Justify::space_between && rectangles.size()>1) step = free/float(rectangles.size()-1);
            else if (style.justify == Justify::space_around) { step = free/float(rectangles.size()); offset=step/2; }
            else if (style.justify == Justify::space_evenly) { step=free/float(rectangles.size()+1); offset=step; }
            for (auto& rectangle : rectangles) {
                if (style.axis == Axis::horizontal) rectangle.x += offset; else rectangle.y += offset;
                offset += step;
            }
        }
        for (std::size_t i = 0; i < children.size(); ++i)
            arrange_node(children[i],inset(rectangles[i],nodes_[children[i]].element->style().margin),intersect(node.clip,content));
    }
    static void apply_paint(PaintStyle& target, const PaintStyle& overlay) {
        if (overlay.background) target.background = overlay.background;
        if (overlay.foreground) target.foreground = overlay.foreground;
        if (overlay.border) target.border = overlay.border;
    }
    bool paint_node(std::size_t index, Scene& scene, Color inherited) const {
        const auto& node = nodes_[index]; if (!node.visible || empty(node.clip)) return true;
        const auto& element = *node.element; const auto& style = element.style();
        auto paint = style.paint;
        if (node.hovered && node.enabled) apply_paint(paint,style.hover);
        if (focus_.focused() == node.entity) apply_paint(paint,style.focus);
        if (pressed_ == node.entity) apply_paint(paint,style.active);
        if (!node.enabled) apply_paint(paint,style.disabled);
        const auto foreground = paint.foreground.value_or(inherited);
        if (!scene.push_clip(node.clip)) return false;
        if (paint.background && !scene.rect({node.bounds,*paint.background,style.radius})) return false;
        const float border = std::min({style.border_width,node.bounds.width/2,node.bounds.height/2});
        if (border > 0 && paint.border) {
            const auto b = node.bounds; const auto color = *paint.border;
            if (!scene.rect({{b.x,b.y,b.width,border},color,0}) || !scene.rect({{b.x,b.y+b.height-border,b.width,border},color,0}) ||
                !scene.rect({{b.x,b.y+border,border,std::max(0.0f,b.height-2*border)},color,0}) ||
                !scene.rect({{b.x+b.width-border,b.y+border,border,std::max(0.0f,b.height-2*border)},color,0})) return false;
        }
        const auto content = inset(node.bounds,edges(style));
        if (element.kind_ == Element::Kind::text) {
            const TextLayout lines(element.text_); std::size_t row = 0;
            for (const auto& line : lines.rows()) {
                if (!scene.text({{content.x,content.y+float(row++)*node.line_height},
                        element.text_.substr(line.byte_begin,line.byte_end-line.byte_begin),foreground,node.font_size})) return false;
            }
        } else if (element.kind_ == Element::Kind::image) { if (!scene.image({content,element.image_,1})) return false; }
        else if (element.kind_ == Element::Kind::custom && element.paint_) { if (!element.paint_(scene,content)) return false; }
        for (const auto child : node.children) if (!paint_node(child,scene,foreground)) return false;
        return scene.pop_clip();
    }
    [[nodiscard]] std::optional<std::size_t> index_of(EntityId id) const noexcept {
        if (id == 0 || id > nodes_.size()) return std::nullopt;
        return static_cast<std::size_t>(id-1);
    }
    [[nodiscard]] std::vector<std::size_t> path_to(std::size_t target) const {
        std::vector<std::size_t> path;
        for (;;) { path.push_back(target); if (target == 0) break; target = nodes_[target].parent; }
        std::reverse(path.begin(),path.end()); return path;
    }
    DispatchResult route_input(const InputEvent& event, std::size_t target) {
        const auto path = path_to(target); EventContext context;
        for (const auto phase : {DispatchPhase::capture,DispatchPhase::bubble}) {
            auto order = path; if (phase == DispatchPhase::bubble) std::reverse(order.begin(),order.end());
            for (const auto index : order) {
                const auto& node = nodes_[index]; if (!node.visible || !node.enabled) continue;
                for (const auto& handler : node.element->inputs_) if (handler.phase == phase && handler.listener) {
                    context.begin_listener(phase,false); handler.listener(event,context);
                    if (context.stopped()) return {context.handled(),context.default_prevented()};
                }
            }
        }
        return {false,context.default_prevented()};
    }
    DispatchResult route_click(std::size_t target, const ClickEvent& event) {
        const auto path = path_to(target); EventContext context;
        for (auto iterator = path.rbegin(); iterator != path.rend(); ++iterator) {
            const auto& node = nodes_[*iterator]; if (!node.visible || !node.enabled) continue;
            for (const auto& listener : node.element->clicks_) if (listener) {
                context.begin_listener(DispatchPhase::bubble,true); listener(event,context);
                if (context.stopped()) return {context.handled(),context.default_prevented()};
            }
        }
        return {false,context.default_prevented()};
    }
    std::optional<std::size_t> nearest(std::optional<std::size_t> start, bool click) const {
        while (start) {
            const auto& node = nodes_[*start];
            if (node.visible && node.enabled && (click ? !node.element->clicks_.empty() : node.element->focusable_)) return start;
            if (*start == 0) break;
            start = node.parent;
        }
        return std::nullopt;
    }
    DispatchResult dispatch_pointer(const PointerEvent& event) {
        if (event.kind == PointerEvent::Kind::cancel) { cancel_pointer(); return {true, false}; }
        const auto hit_entity = entities_.hit_test(event.position);
        const auto hit = hit_entity ? index_of(*hit_entity) : std::nullopt;
        update_hover(event.kind == PointerEvent::Kind::leave ? std::nullopt : std::optional<Point>(event.position));
        const auto captured = index_of(focus_.captured());
        const auto target = captured ? captured : hit;
        auto result = target ? route_input(InputEvent(event),*target) : DispatchResult{};
        if (event.kind == PointerEvent::Kind::down && event.button == MouseButton::left && !result.default_prevented) {
            if (const auto nearest_focus = nearest(hit,false)) { (void)change_focus(nodes_[*nearest_focus].entity); paint_dirty_ = true; }
            auto pressed = hit;
            while (pressed) {
                const auto& node = nodes_[*pressed];
                if (node.visible && node.enabled && (node.element->pointer_capture_ || !node.element->clicks_.empty())) break;
                if (*pressed == 0) { pressed.reset(); break; }
                pressed = node.parent;
            }
            pressed_ = pressed ? nodes_[*pressed].entity : 0;
            if (pressed_) { (void)focus_.capture(pressed_); paint_dirty_ = true; }
        } else if (event.kind == PointerEvent::Kind::up && event.button == MouseButton::left) {
            const auto previous = index_of(pressed_); const auto clicked = nearest(hit,true);
            pressed_ = 0; focus_.release_capture(); paint_dirty_ = true;
            if (!result.default_prevented && previous && previous == clicked) result = route_click(*previous,{event.position,event.button});
        }
        return result;
    }
    void update_hover(std::optional<Point> pointer) {
        last_pointer_ = pointer;
        const auto entity = pointer ? entities_.hit_test(*pointer) : std::nullopt;
        const auto hit = entity ? index_of(*entity) : std::nullopt;
        const auto hover_path = hit ? path_to(*hit) : std::vector<std::size_t>{};
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const bool hover = std::find(hover_path.begin(),hover_path.end(),i) != hover_path.end();
            if (nodes_[i].hovered != hover) { nodes_[i].hovered = hover; paint_dirty_ = true; }
        }
    }
    DispatchResult dispatch_bindings(const KeyEvent& key) {
        const auto path = path_to(index_of(focus_.focused()).value_or(0));
        struct Candidate { std::size_t binding,depth; };
        std::vector<Candidate> candidates;
        for (std::size_t i = 0; i < bindings_.size(); ++i) {
            const auto& binding = bindings_[i]; if (!binding.stroke.matches(key) || (!binding.allow_repeat && key.repeat)) continue;
            std::optional<std::size_t> depth = binding.context.empty() ? std::optional<std::size_t>(0) : std::nullopt;
            for (std::size_t d = 0; d < path.size(); ++d)
                if (nodes_[path[d]].element->key_context_ == binding.context && !binding.context.empty()) depth = d+1;
            if (depth) candidates.push_back({i,*depth});
        }
        std::sort(candidates.begin(),candidates.end(),[](auto a,auto b) { return a.depth != b.depth ? a.depth>b.depth : a.binding>b.binding; });
        for (const auto candidate : candidates) {
            const auto result = dispatch_action(bindings_[candidate.binding].action);
            if (result.handled || result.default_prevented) return result;
        }
        return {};
    }
    Element root_;
    EntityTree entities_;
    std::size_t maximum_depth_;
    std::vector<Node> nodes_;
    std::unordered_map<std::string,std::size_t> ids_;
    FocusScope focus_;
    std::vector<FocusScopeState> scope_states_;
    EntityId pressed_{};
    std::optional<Point> last_pointer_;
    Rect viewport_{};
    bool paint_dirty_{true};
    std::vector<KeyBinding> bindings_;
    std::vector<std::pair<std::string,ActionListener>> globals_;
};
} // namespace cx::gpui
