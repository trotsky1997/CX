#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

// Owning tab model. IDs are assigned once and remain stable across reorders.
// Closing the active tab selects the most recently active surviving tab.
class Tabs {
public:
    using Id = std::uint64_t;
    static constexpr std::size_t capacity = 256;

    struct Tab {
        Id id{};
        std::string title;
        bool pinned{};
    };

    [[nodiscard]] const std::vector<Tab>& entries() const noexcept { return tabs_; }
    [[nodiscard]] Id active() const noexcept { return active_; }
    [[nodiscard]] std::size_t size() const noexcept { return tabs_.size(); }
    [[nodiscard]] bool empty() const noexcept { return tabs_.empty(); }

    // Returns zero when full or when the ID space is exhausted.
    Id open(std::string title, bool pinned = false) {
        if (tabs_.size() >= capacity || next_id_ == 0) return 0;
        const Id id = next_id_++;
        Tab tab{id, std::move(title), pinned};
        auto at = pinned ? pinned_end() : tabs_.end();
        tabs_.insert(at, std::move(tab));
        activate(id);
        return id;
    }

    [[nodiscard]] bool contains(Id id) const noexcept { return find(id) != tabs_.end(); }

    bool select(Id id) {
        if (!contains(id)) return false;
        activate(id);
        return true;
    }

    bool close(Id id) {
        auto it = find(id);
        if (it == tabs_.end()) return false;
        const bool was_active = active_ == id;
        tabs_.erase(it);
        erase_from_history(id);
        if (was_active) active_ = history_.empty() ? 0 : history_.front();
        return true;
    }

    bool set_pinned(Id id, bool pinned) {
        auto it = find(id);
        if (it == tabs_.end()) return false;
        if (it->pinned == pinned) return true;
        Tab tab = std::move(*it);
        tabs_.erase(it);
        tab.pinned = pinned;
        auto at = pinned ? pinned_end() : tabs_.end();
        tabs_.insert(at, std::move(tab));
        return true;
    }

    // Reorders within the pinned or unpinned group; pinned tabs cannot cross
    // the group boundary. The requested index is clamped to that group.
    bool reorder(Id id, std::size_t index) {
        auto it = find(id);
        if (it == tabs_.end()) return false;
        const bool pinned = it->pinned;
        const std::size_t first = pinned ? 0 : pinned_count();
        const std::size_t count = pinned ? pinned_count() : tabs_.size() - first;
        const std::size_t target = first + std::min(index, count - 1);
        const std::size_t from = static_cast<std::size_t>(it - tabs_.begin());
        if (from == target) return true;
        Tab tab = std::move(*it);
        tabs_.erase(it);
        tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(target), std::move(tab));
        return true;
    }

    bool next() { return step(1); }
    bool previous() { return step(-1); }

    // Returns one clipped rectangle per tab, in model order. Tabs are laid out
    // left-to-right using a finite positive width and clipped to the area.
    [[nodiscard]] std::vector<Rect> visible_geometry(Rect area, float tab_width) const {
        area = detail::normalized(area);
        tab_width = detail::nonnegative_dimension(tab_width);
        std::vector<Rect> result;
        result.reserve(tabs_.size());
        if (tab_width == 0.0F || area.width == 0.0F || area.height == 0.0F) return result;
        for (std::size_t i = 0; i < tabs_.size(); ++i) {
            const float x = area.x + static_cast<float>(i) * tab_width;
            if (x >= area.x + area.width) break;
            result.push_back(intersect({x, area.y, tab_width, area.height}, area));
        }
        return result;
    }

private:
    using Iterator = std::vector<Tab>::iterator;
    using ConstIterator = std::vector<Tab>::const_iterator;
    Iterator find(Id id) noexcept {
        return std::find_if(tabs_.begin(), tabs_.end(), [id](const Tab& t) { return t.id == id; });
    }
    ConstIterator find(Id id) const noexcept {
        return std::find_if(tabs_.begin(), tabs_.end(), [id](const Tab& t) { return t.id == id; });
    }
    Iterator pinned_end() noexcept {
        return std::find_if(tabs_.begin(), tabs_.end(), [](const Tab& t) { return !t.pinned; });
    }
    std::size_t pinned_count() const noexcept {
        return static_cast<std::size_t>(std::count_if(tabs_.begin(), tabs_.end(), [](const Tab& t) { return t.pinned; }));
    }
    void erase_from_history(Id id) {
        history_.erase(std::remove(history_.begin(), history_.end(), id), history_.end());
    }
    void activate(Id id) {
        erase_from_history(id);
        history_.insert(history_.begin(), id);
        active_ = id;
    }
    bool step(int direction) {
        if (tabs_.empty()) return false;
        auto it = find(active_);
        std::size_t index = it == tabs_.end() ? 0 : static_cast<std::size_t>(it - tabs_.begin());
        const auto n = tabs_.size();
        index = direction > 0 ? (index + 1) % n : (index + n - 1) % n;
        activate(tabs_[index].id);
        return true;
    }

    std::vector<Tab> tabs_;
    std::vector<Id> history_;
    Id active_{};
    Id next_id_{1};
};

} // namespace cx::gpui
