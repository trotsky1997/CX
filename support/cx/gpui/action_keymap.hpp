#pragma once

#include "actions.hpp"

#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cx::gpui {

// A keymap binding may be limited to one focused view. View zero means that
// the binding is eligible regardless of focus. Bindings in active nested
// scopes are considered before bindings in their parent scopes.
class ActionKeymap {
public:
    using ScopeId = std::uint64_t;
    using BindingId = std::uint64_t;
    using Handler = std::function<DispatchResult(const Action&)>;
    enum class Trigger { press, release };

    struct BindingOptions {
        ViewId focus_view{};
        int priority{};
        Trigger trigger{Trigger::press};
        bool allow_repeat{true};
    };

    // The root scope is always active. A pushed scope becomes the current
    // scope; pop_scope returns to its parent. Scopes can be explicitly
    // activated later, which is useful when focus changes between panels.
    ActionKeymap() { scopes_.push_back(Scope{1, 0}); next_scope_id_ = 2; }

    [[nodiscard]] ScopeId root_scope() const noexcept { return 1; }
    [[nodiscard]] ScopeId current_scope() const noexcept { return scopes_.back().id; }
    [[nodiscard]] std::size_t scope_depth() const noexcept { return scopes_.size(); }

    ScopeId push_scope() {
        const auto id = next_scope_id_++;
        scopes_.push_back(Scope{id, current_scope()});
        known_scopes_.push_back(scopes_.back());
        return id;
    }
    bool pop_scope() noexcept {
        if (scopes_.size() <= 1) return false;
        scopes_.pop_back();
        return true;
    }

    // Activates a scope and its ancestors. Returns false for an unknown scope.
    bool activate_scope(ScopeId id) noexcept {
        std::vector<Scope> path;
        ScopeId cursor = id;
        for (;;) {
            const auto* scope = find_scope(cursor);
            if (!scope) return false;
            path.push_back(*scope);
            if (scope->parent == 0) break;
            cursor = scope->parent;
        }
        scopes_.assign(path.rbegin(), path.rend());
        return true;
    }

    BindingId bind(KeyBinding binding, BindingOptions options = {0,0,Trigger::press,true}) {
        const auto id = next_binding_id_++;
        bindings_.push_back(Entry{id, current_scope(), std::move(binding), options});
        return id;
    }
    BindingId bind(KeyStroke stroke, Action action, BindingOptions options = {0,0,Trigger::press,true}) {
        return bind(KeyBinding{stroke, std::move(action), {}, options.allow_repeat}, options);
    }
    BindingId bind(std::string_view spelling, Action action, BindingOptions options = {0,0,Trigger::press,true}) {
        return bind(KeyStroke::parse(spelling), std::move(action), options);
    }
    bool erase(BindingId id) noexcept {
        for (auto it = bindings_.begin(); it != bindings_.end(); ++it) {
            if (it->id == id) { bindings_.erase(it); return true; }
        }
        return false;
    }
    void clear_scope(ScopeId id) noexcept {
        for (auto it = bindings_.begin(); it != bindings_.end();) {
            if (it->scope == id) it = bindings_.erase(it); else ++it;
        }
    }

    // Only KeyEvent alternatives participate; text and composition input can
    // never accidentally activate a shortcut. A matching action is consumed
    // when its handler reports handled. An unhandled action falls through to
    // the next eligible binding.
    DispatchResult dispatch(const InputEvent& input, ViewId focused, const Handler& handler) const {
        const auto* event = std::get_if<KeyEvent>(&input);
        if (!event) return {};
        std::vector<std::pair<std::size_t,const Entry*>> eligible;
        for (const auto& entry : bindings_) {
            std::size_t depth = 0;
            if (!is_active(entry.scope, depth)) continue;
            if (entry.options.focus_view != 0 && entry.options.focus_view != focused) continue;
            if (entry.binding.stroke.key != event->key ||
                entry.binding.stroke.modifiers != event->modifiers) continue;
            if ((entry.options.trigger == Trigger::press) != event->pressed) continue;
            if (event->repeat && !entry.options.allow_repeat) continue;
            eligible.emplace_back(depth,&entry);
        }
        if(!handler) return {};
        std::stable_sort(eligible.begin(),eligible.end(),[](const auto& left,const auto& right) {
            return left.first!=right.first?left.first>right.first:
                left.second->options.priority>right.second->options.priority;
        });
        // Own the selected actions before callbacks can change the keymap.
        std::vector<Action> actions;
        for(const auto& selected:eligible) actions.push_back(selected.second->binding.action);
        DispatchResult observed{};
        for(const auto& action:actions) {
            auto result=handler(action);
            if(result.handled) return result;
            observed.default_prevented=observed.default_prevented || result.default_prevented;
        }
        return observed;
    }

private:
    struct Scope { ScopeId id; ScopeId parent; };
    struct Entry { BindingId id; ScopeId scope; KeyBinding binding; BindingOptions options; };
    [[nodiscard]] const Scope* find_scope(ScopeId id) const noexcept {
        if (id == 1) return &root_;
        for (const auto& scope : known_scopes_) if (scope.id == id) return &scope;
        return nullptr;
    }
    [[nodiscard]] bool is_active(ScopeId id, std::size_t& depth) const noexcept {
        for (std::size_t i = 0; i < scopes_.size(); ++i) {
            if (scopes_[i].id == id) { depth = i; return true; }
        }
        return false;
    }

    Scope root_{1, 0};
    std::vector<Scope> scopes_;
    std::vector<Scope> known_scopes_;
    std::vector<Entry> bindings_;
    ScopeId next_scope_id_{2};
    BindingId next_binding_id_{1};
};

} // namespace cx::gpui
