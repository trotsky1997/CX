#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

struct MenuItem {
    enum class Kind { action, submenu, separator };

    Kind kind{Kind::action};
    std::string label;
    std::string action_id;
    std::string accelerator;
    bool enabled{true};
    bool checked{false};
    std::vector<MenuItem> children;

    [[nodiscard]] static MenuItem action(std::string label, std::string id,
                                         std::string accelerator = {},
                                         bool enabled = true, bool checked = false) {
        return {Kind::action, std::move(label), std::move(id),
                std::move(accelerator), enabled, checked, {}};
    }

    [[nodiscard]] static MenuItem submenu(std::string label,
                                          std::vector<MenuItem> children,
                                          bool enabled = true) {
        return {Kind::submenu, std::move(label), {}, {}, enabled, false,
                std::move(children)};
    }

    [[nodiscard]] static MenuItem separator() {
        return {Kind::separator, {}, {}, {}, false, false, {}};
    }
};

// UI-thread-owned navigation state over a declarative menu tree. Activation
// returns only the declared action id; callers decide how to route that id.
class MenuModel {
public:
    explicit MenuModel(std::vector<MenuItem> items) : roots_(std::move(items)) {
        select_first(current());
    }

    [[nodiscard]] const std::vector<MenuItem>& items() const noexcept {
        return current();
    }

    [[nodiscard]] std::optional<std::size_t> selected_index() const noexcept {
        if (selected_ == npos) return std::nullopt;
        return selected_;
    }
    [[nodiscard]] const std::vector<std::size_t>& submenu_path() const noexcept { return path_; }
    bool select(std::size_t index) noexcept {
        const auto& level=current();
        if(index>=level.size() || !selectable(level[index])) return false;
        selected_=index; return true;
    }
    bool select_edge(bool last) noexcept {
        const auto& level=current();
        for(std::size_t step=0;step<level.size();++step) {
            const auto index=last?level.size()-1-step:step;
            if(select(index)) return true;
        }
        return false;
    }

    bool move_next() noexcept { return move(1); }
    bool move_previous() noexcept { return move(-1); }

    // Right enters the selected enabled submenu. Left returns to its parent
    // and restores the submenu row as the selection.
    bool enter_submenu() noexcept {
        const auto& level = current();
        if (selected_ == npos || selected_ >= level.size()) return false;
        const auto& item = level[selected_];
        if (item.kind != MenuItem::Kind::submenu || !item.enabled) return false;
        path_.push_back(selected_);
        selected_ = first_selectable(item.children);
        return true;
    }

    bool leave_submenu() noexcept {
        if (path_.empty()) return false;
        selected_ = path_.back();
        path_.pop_back();
        return true;
    }

    [[nodiscard]] std::optional<std::string> activate() const {
        const auto& level = current();
        if (selected_ == npos || selected_ >= level.size()) return std::nullopt;
        const auto& item = level[selected_];
        if (item.kind != MenuItem::Kind::action || !item.enabled ||
            item.action_id.empty()) return std::nullopt;
        return item.action_id;
    }

private:
    static constexpr std::size_t npos = static_cast<std::size_t>(-1);

    [[nodiscard]] const std::vector<MenuItem>& current() const noexcept {
        const std::vector<MenuItem>* level = &roots_;
        for (const auto index : path_) {
            if (index >= level->size()) return roots_;
            level = &(*level)[index].children;
        }
        return *level;
    }

    [[nodiscard]] static bool selectable(const MenuItem& item) noexcept {
        return item.enabled && item.kind != MenuItem::Kind::separator;
    }

    [[nodiscard]] static std::size_t first_selectable(
        const std::vector<MenuItem>& level) noexcept {
        for (std::size_t i = 0; i < level.size(); ++i)
            if (selectable(level[i])) return i;
        return npos;
    }

    static void select_first(const std::vector<MenuItem>& level,
                             std::size_t& selected) noexcept {
        selected = first_selectable(level);
    }

    void select_first(const std::vector<MenuItem>& level) noexcept {
        select_first(level, selected_);
    }

    bool move(int direction) noexcept {
        const auto& level = current();
        if (level.empty()) return false;
        const std::size_t start = selected_ == npos
            ? (direction > 0 ? level.size() - 1 : 0) : selected_;
        for (std::size_t step = 1; step <= level.size(); ++step) {
            const auto index = direction > 0
                ? (start + step) % level.size()
                : (start + level.size() - (step % level.size())) % level.size();
            if (selectable(level[index])) {
                selected_ = index;
                return true;
            }
        }
        selected_ = npos;
        return false;
    }

    std::vector<MenuItem> roots_;
    std::vector<std::size_t> path_;
    std::size_t selected_{npos};
};

} // namespace cx::gpui
