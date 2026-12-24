#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx::gpui {

enum class AccessibilityRole {
    Window,
    Group,
    Label,
    Button,
    TextInput,
    Checkbox,
    Slider,
    Image,
    TabList,
    Tab,
    TabPanel,
    Table,
    Row,
    ColumnHeader,
    Cell,
    Splitter,
    ComboBox,
    ListBox,
    Option,
    ProgressBar,
    RadioButton,
    MenuBar,
    Menu,
    MenuItem,
    Separator
};

struct AccessibilityTextSelection {
    std::size_t caret_utf8{}, caret_utf16{};
    std::size_t selection_start_utf8{}, selection_end_utf8{};
    std::size_t selection_start_utf16{}, selection_end_utf16{};
    bool read_only{};
    bool value_exposed{};
    std::string selected_text;
};

struct AccessibilityNode {
    std::uint64_t id = 0;
    std::uint64_t parent = 0;
    AccessibilityRole role = AccessibilityRole::Group;
    Rect bounds{};
    std::string label;
    std::string value;
    bool enabled = true;
    bool focused = false;
    bool checked = false;
    bool selected = false;
    bool expanded = false;
    std::optional<AccessibilityTextSelection> text_selection;
};

class AccessibilityTree {
public:
    using Node = AccessibilityNode;

    // Replaces the tree only when the supplied nodes form one valid rooted tree.
    [[nodiscard]] bool replace(std::span<const Node> nodes) {
        std::unordered_map<std::uint64_t, std::size_t> index;
        index.reserve(nodes.size());
        std::size_t root_index = nodes.size();
        std::size_t focused_count = 0;

        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const auto& node = nodes[i];
            if (node.id == 0 || !index.emplace(node.id, i).second) return false;
            if (node.focused) {
                ++focused_count;
                if (!node.enabled) return false;
            }
            if (node.parent == 0) {
                if (root_index != nodes.size()) return false;
                root_index = i;
            }
        }
        if (root_index == nodes.size() || focused_count > 1) return false;
        if (nodes[root_index].role != AccessibilityRole::Window) return false;

        std::vector<std::vector<std::size_t>> children(nodes.size());
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (i == root_index) continue;
            const auto parent = index.find(nodes[i].parent);
            if (parent == index.end()) return false;
            children[parent->second].push_back(i);
        }

        // Reachability from the unique root rejects both cycles and detached cycles.
        std::vector<std::size_t> order;
        order.reserve(nodes.size());
        std::vector<std::size_t> stack{root_index};
        while (!stack.empty()) {
            const auto current = stack.back();
            stack.pop_back();
            order.push_back(current);
            for (auto it = children[current].rbegin(); it != children[current].rend(); ++it)
                stack.push_back(*it);
        }
        if (order.size() != nodes.size()) return false;

        std::vector<Node> next_nodes(nodes.begin(), nodes.end());
        std::vector<std::uint64_t> next_order;
        next_order.reserve(order.size());
        for (const auto i : order) next_order.push_back(nodes[i].id);

        nodes_.swap(next_nodes);
        index_.swap(index);
        children_.swap(children);
        order_.swap(next_order);
        root_id_ = nodes_[root_index].id;
        return true;
    }

    [[nodiscard]] const Node* root() const noexcept { return find(root_id_); }
    [[nodiscard]] const Node* find(std::uint64_t id) const noexcept {
        const auto it = index_.find(id);
        return it == index_.end() ? nullptr : &nodes_[it->second];
    }
    [[nodiscard]] const Node* lookup(std::uint64_t id) const noexcept { return find(id); }

    [[nodiscard]] std::vector<const Node*> children(std::uint64_t id) const {
        std::vector<const Node*> result;
        const auto it = index_.find(id);
        if (it == index_.end()) return result;
        result.reserve(children_[it->second].size());
        for (const auto child : children_[it->second]) result.push_back(&nodes_[child]);
        return result;
    }

    // Pointers remain valid until the next successful replace or tree destruction.
    [[nodiscard]] std::vector<const Node*> selected_children(std::uint64_t id) const {
        std::vector<const Node*> result;
        const auto it = index_.find(id);
        if (it == index_.end()) return result;
        for (const auto child : children_[it->second]) {
            if (nodes_[child].selected) result.push_back(&nodes_[child]);
        }
        return result;
    }

    [[nodiscard]] const Node* focused() const noexcept {
        for (const auto& node : nodes_) if (node.focused) return &node;
        return nullptr;
    }
    [[nodiscard]] const Node* focus() const noexcept { return focused(); }

    [[nodiscard]] const Node* hit_test(double x, double y) const noexcept {
        for (auto it = order_.rbegin(); it != order_.rend(); ++it) {
            const auto* node = find(*it);
            if (node && node->enabled && std::isfinite(static_cast<float>(x)) && std::isfinite(static_cast<float>(y)) &&
                contains(node->bounds, Point{static_cast<float>(x),static_cast<float>(y)})) return node;
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<const Node*> ordered() const {
        std::vector<const Node*> result;
        result.reserve(order_.size());
        for (const auto id : order_) result.push_back(find(id));
        return result;
    }
    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }

private:
    std::vector<Node> nodes_;
    std::unordered_map<std::uint64_t, std::size_t> index_;
    std::vector<std::vector<std::size_t>> children_;
    std::vector<std::uint64_t> order_;
    std::uint64_t root_id_ = 0;
};

} // namespace cx::gpui
