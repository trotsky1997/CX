#pragma once
#include "actions.hpp"
#include "style.hpp"
#include "scene.hpp"
#include <initializer_list>
#include <span>
#include <string>
#include <typeindex>
#include <vector>

namespace cx::gpui {
struct ClickEvent { Point position{}; MouseButton button{MouseButton::left}; };
struct FocusEvent {
    bool focused{};
    // Counterpart ID for an in-tree focus move, or empty on window blur/removal.
    std::string related_target;
};
using InputListener = std::function<void(const InputEvent&, EventContext&)>;
using ClickListener = std::function<void(const ClickEvent&, EventContext&)>;
using FocusListener = std::function<void(const FocusEvent&, EventContext&)>;

class ElementTree;
class Element : public Styled<Element> {
public:
    enum class Kind { container, text, image, custom };
    explicit Element(Kind kind = Kind::container) : kind_(kind) {}
    Element& id(std::string value) {
        if (value.empty()) throw std::invalid_argument("element id cannot be empty");
        id_ = std::move(value); return *this;
    }
    [[nodiscard]] const std::string& id() const noexcept { return id_; }
    Element& key_context(std::string value) { key_context_ = std::move(value); return *this; }
    Element& focusable(bool value = true) { focusable_ = value; return *this; }
    // Explicit drag capture is independent of click activation and tab focus.
    // Captured move/up events keep routing to this stable element ID.
    Element& pointer_capture(bool value = true) { pointer_capture_ = value; return *this; }
    Element& tab_stop(bool value = true) { return focusable(value); }
    Element& child(Element value) { children_.push_back(std::move(value)); return *this; }
    Element& child(std::string value) {
        Element result(Kind::text); result.text_ = std::move(value); return child(std::move(result));
    }
    Element& child(const char* value) { return child(std::string(value ? value : "")); }
    Element& children(std::vector<Element> values) {
        for (auto& value : values) children_.push_back(std::move(value));
        return *this;
    }
    Element& children(std::initializer_list<Element> values) {
        children_.insert(children_.end(), values.begin(), values.end()); return *this;
    }
    template<class Function> Element& when(bool condition, Function function) {
        if (condition) std::invoke(function, *this);
        return *this;
    }
    Element& on_click(ClickListener listener) { clicks_.push_back(std::move(listener)); focusable_ = true; return *this; }
    Element& on_focus(FocusListener listener) { focuses_.push_back(std::move(listener)); return *this; }
    Element& on_input(InputListener listener) { inputs_.push_back({DispatchPhase::bubble, std::move(listener)}); return *this; }
    Element& capture_input(InputListener listener) { inputs_.push_back({DispatchPhase::capture, std::move(listener)}); return *this; }
    Element& on_action(std::string name, ActionListener listener) {
        actions_.push_back({std::move(name), DispatchPhase::bubble, typeid(void), std::move(listener)}); return *this;
    }
    Element& capture_action(std::string name, ActionListener listener) {
        actions_.push_back({std::move(name), DispatchPhase::capture, typeid(void), std::move(listener)}); return *this;
    }
    template<class T, class Function> Element& on_action(Function listener) {
        return typed_action<T>(DispatchPhase::bubble, std::move(listener));
    }
    template<class T, class Function> Element& capture_action(Function listener) {
        return typed_action<T>(DispatchPhase::capture, std::move(listener));
    }
    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] const std::string& text_value() const noexcept { return text_; }
    [[nodiscard]] const std::vector<Element>& child_elements() const noexcept { return children_; }
    static Element text(std::string value) { Element out(Kind::text); out.text_ = std::move(value); return out; }
    static Element image(std::uint64_t image, Size preferred) {
        Element out(Kind::image); out.image_ = image; out.intrinsic_ = preferred; return out;
    }
    static Element custom(std::function<Size(Size)> measure,
                          std::function<bool(Scene&, Rect)> paint) {
        Element out(Kind::custom); out.measure_ = std::move(measure); out.paint_ = std::move(paint); return out;
    }
private:
    friend class ElementTree;
    struct InputHandler { DispatchPhase phase; InputListener listener; };
    struct ActionHandler { std::string name; DispatchPhase phase; std::type_index type; ActionListener listener; };
    template<class T, class Function> Element& typed_action(DispatchPhase phase, Function listener) {
        std::function<void(const T&, EventContext&)> callback = std::move(listener);
        actions_.push_back({std::string(T::action_name), phase, typeid(T),
            [callback = std::move(callback)](const Action& action, EventContext& context) {
                if (const auto* value = action.get<T>()) callback(*value, context);
            }});
        return *this;
    }
    Kind kind_;
    std::string id_, key_context_, text_;
    std::uint64_t image_{};
    Size intrinsic_{};
    bool focusable_{};
    bool pointer_capture_{};
    std::vector<Element> children_;
    std::vector<ClickListener> clicks_;
    std::vector<FocusListener> focuses_;
    std::vector<InputHandler> inputs_;
    std::vector<ActionHandler> actions_;
    std::function<Size(Size)> measure_;
    std::function<bool(Scene&, Rect)> paint_;
};
[[nodiscard]] inline Element div() { return Element{}; }
[[nodiscard]] inline Element text(std::string value) { return Element::text(std::move(value)); }
[[nodiscard]] inline Element image_element(std::uint64_t image, Size preferred) { return Element::image(image, preferred); }
} // namespace cx::gpui
