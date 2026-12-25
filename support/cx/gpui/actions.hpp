#pragma once
#include "input.hpp"
#include <any>
#include <cctype>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace cx::gpui {

// Names are application namespaces (for example "counter.increment"). Typed
// actions can carry arbitrary copyable C++ data without encoding it as text.
struct Action {
    std::string name;
    std::any payload;
    explicit Action(std::string value) : name(std::move(value)) {}
    template<class T> static Action named(std::string name, T value) {
        Action result(std::move(name)); result.payload = std::move(value); return result;
    }
    template<class T> static Action of(T value = {}) { return named(std::string(T::action_name), std::move(value)); }
    template<class T> [[nodiscard]] const T* get() const noexcept { return std::any_cast<T>(&payload); }
};

enum class DispatchPhase { capture, bubble };
class EventContext {
public:
    [[nodiscard]] DispatchPhase phase() const noexcept { return phase_; }
    [[nodiscard]] bool handled() const noexcept { return handled_; }
    [[nodiscard]] bool stopped() const noexcept { return stopped_; }
    [[nodiscard]] bool default_prevented() const noexcept { return prevented_; }
    void stop_propagation() noexcept { handled_ = true; stopped_ = true; }
    void propagate() noexcept { handled_ = false; stopped_ = false; }
    void prevent_default() noexcept { prevented_ = true; }
    // Called by the local router before each listener. Bubble action handlers
    // consume by default; capture listeners and raw input listeners continue.
    void begin_listener(DispatchPhase phase, bool consume) noexcept {
        phase_ = phase; handled_ = consume; stopped_ = consume;
    }
private:
    DispatchPhase phase_{DispatchPhase::bubble};
    bool handled_{}, stopped_{}, prevented_{};
};
struct DispatchResult {
    bool handled{}, default_prevented{};
    explicit operator bool() const noexcept { return handled; }
};

struct KeyStroke {
    Key key{Key::unknown};
    std::uint8_t modifiers{};
    friend bool operator==(const KeyStroke&, const KeyStroke&) = default;
    [[nodiscard]] bool matches(const KeyEvent& event) const noexcept {
        return event.pressed && event.key == key && event.modifiers == modifiers;
    }
    static KeyStroke parse(std::string_view spelling, Modifier secondary = Modifier::control) {
        std::string text(spelling);
        for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (text.empty() || text.find_first_of(" \t\r\n") != std::string::npos)
            throw std::invalid_argument("key binding requires one supported keystroke");
        KeyStroke out;
        std::size_t begin = 0;
        for (;;) {
            const auto dash = text.find('-', begin);
            if (dash == std::string::npos) break;
            const auto modifier = text.substr(begin, dash - begin);
            std::uint8_t bit;
            if (modifier == "ctrl" || modifier == "control") bit = static_cast<std::uint8_t>(Modifier::control);
            else if (modifier == "shift") bit = static_cast<std::uint8_t>(Modifier::shift);
            else if (modifier == "alt") bit = static_cast<std::uint8_t>(Modifier::alt);
            else if (modifier == "cmd" || modifier == "super") bit = static_cast<std::uint8_t>(Modifier::super);
            else if (modifier == "secondary") bit = static_cast<std::uint8_t>(secondary);
            else throw std::invalid_argument("unknown key modifier: " + modifier);
            if (out.modifiers & bit) throw std::invalid_argument("duplicate key modifier");
            out.modifiers |= bit; begin = dash + 1;
        }
        const auto key = text.substr(begin);
        const std::pair<std::string_view,Key> names[] = {
            {"tab",Key::tab},{"enter",Key::enter},{"escape",Key::escape},{"space",Key::space},
            {"left",Key::left},{"right",Key::right},{"up",Key::up},{"down",Key::down},
            {"home",Key::home},{"end",Key::end},{"backspace",Key::backspace},{"delete",Key::delete_key},
            {"a",Key::a},{"c",Key::c},{"v",Key::v},{"x",Key::x},{"z",Key::z},{"y",Key::y},{"f",Key::f},{"g",Key::g},
            {"f5",Key::f5},{"f6",Key::f6}};
        for (const auto& [name,value] : names) if (key == name) { out.key = value; return out; }
        throw std::invalid_argument("key is not represented by the platform input API: " + key);
    }
};
struct KeyBinding {
    KeyStroke stroke;
    Action action;
    std::string context;
    bool allow_repeat{true};
    KeyBinding(KeyStroke stroke, Action action, std::string context = {}, bool allow_repeat = true)
        : stroke(stroke), action(std::move(action)), context(std::move(context)), allow_repeat(allow_repeat) {}
    KeyBinding(std::string_view stroke, Action action, std::string context = {}, bool allow_repeat = true)
        : KeyBinding(KeyStroke::parse(stroke), std::move(action), std::move(context), allow_repeat) {}
};
using ActionListener = std::function<void(const Action&, EventContext&)>;
} // namespace cx::gpui
