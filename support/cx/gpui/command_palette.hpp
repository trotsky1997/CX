#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::gpui {

// A local, explicitly populated command list. Selecting an action only returns
// its id; execution remains the caller's responsibility.
class CommandPalette {
public:
    struct Action {
        std::string id;
        std::string title;
        std::string shortcut;
        std::string context;
    };

    explicit CommandPalette(std::size_t max_actions = 256,
                            std::size_t max_query_bytes = 128)
        : max_actions_(max_actions), max_query_bytes_(max_query_bytes) {}

    // Rejects empty ids/titles, duplicate ids, and additions past the bound.
    bool register_action(Action action) {
        if (action.id.empty() || action.title.empty() || actions_.size() >= max_actions_ ||
            std::any_of(actions_.begin(), actions_.end(), [&](const Action& existing) {
                return existing.id == action.id;
            })) return false;
        actions_.push_back(std::move(action));
        rebuild();
        return true;
    }

    // Queries longer than the configured bound are rejected without changing state.
    bool set_query(std::string_view query) {
        if (query.size() > max_query_bytes_) return false;
        query_.assign(query);
        rebuild();
        return true;
    }

    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] std::size_t size() const noexcept { return visible_.size(); }
    [[nodiscard]] bool empty() const noexcept { return visible_.empty(); }

    [[nodiscard]] const Action* visible_at(std::size_t index) const noexcept {
        return index < visible_.size() ? &actions_[visible_[index]] : nullptr;
    }

    [[nodiscard]] std::optional<std::size_t> selection() const noexcept {
        if (visible_.empty()) return std::nullopt;
        return selected_;
    }

    void move_selection(int delta) noexcept {
        if (visible_.empty() || delta == 0) return;
        const auto count = static_cast<long long>(visible_.size());
        const auto current = static_cast<long long>(selected_);
        const auto step = delta % count;
        selected_ = static_cast<std::size_t>((current + step + count) % count);
    }

    // Returns the selected id without invoking or otherwise executing the action.
    [[nodiscard]] std::optional<std::string> select() const {
        if (visible_.empty()) return std::nullopt;
        return actions_[visible_[selected_]].id;
    }

private:
    static unsigned char folded(char c) noexcept {
        const auto byte = static_cast<unsigned char>(c);
        return byte >= 'A' && byte <= 'Z' ? static_cast<unsigned char>(byte + ('a' - 'A')) : byte;
    }

    static bool prefix_match(std::string_view text, std::string_view query) noexcept {
        if (query.size() > text.size()) return false;
        for (std::size_t i = 0; i < query.size(); ++i)
            if (folded(text[i]) != folded(query[i])) return false;
        return true;
    }

    static bool subsequence_match(std::string_view text, std::string_view query) noexcept {
        std::size_t q = 0;
        for (char c : text) {
            if (q < query.size() && folded(c) == folded(query[q])) ++q;
        }
        return q == query.size();
    }

    static int rank(const Action& action, std::string_view query) noexcept {
        if (query.empty()) return 0;
        if (prefix_match(action.title, query)) return 0;
        if (subsequence_match(action.title, query)) return 1;
        if (prefix_match(action.id, query)) return 2;
        if (subsequence_match(action.id, query)) return 3;
        if (prefix_match(action.shortcut, query)) return 4;
        if (subsequence_match(action.shortcut, query)) return 5;
        if (prefix_match(action.context, query)) return 6;
        if (subsequence_match(action.context, query)) return 7;
        return -1;
    }

    void rebuild() {
        visible_.clear();
        std::vector<int> ranks;
        ranks.reserve(actions_.size());
        for (std::size_t i = 0; i < actions_.size(); ++i) {
            const int value = rank(actions_[i], query_);
            if (value >= 0) {
                visible_.push_back(i);
                ranks.push_back(value);
            }
        }
        // Stable ordering keeps registration order for equal-ranked actions.
        std::vector<std::size_t> order(visible_.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return ranks[a] < ranks[b];
        });
        std::vector<std::size_t> sorted;
        sorted.reserve(order.size());
        for (const auto i : order) sorted.push_back(visible_[i]);
        visible_ = std::move(sorted);
        selected_ = 0;
    }

    std::size_t max_actions_;
    std::size_t max_query_bytes_;
    std::vector<Action> actions_;
    std::vector<std::size_t> visible_;
    std::string query_;
    std::size_t selected_{};
};

} // namespace cx::gpui
