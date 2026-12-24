#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

using TreeNodeId = std::uint64_t;

struct TreeRow {
    TreeNodeId id{};
    std::size_t depth{};
    std::string text;
    bool expanded{};
    bool has_children{};
};

enum class TreeNavigation { up, down, home, end, left, right };

// A single-root, owning tree. IDs are supplied by the caller and remain stable
// until removal. ID zero is reserved for the root's parent sentinel.
class TreeModel {
public:
    explicit TreeModel(std::size_t maximum_count = default_maximum_count)
        : maximum_count_(maximum_count) {}

    // Adds a node under parent. The first node must use parent 0; subsequent
    // nodes require an existing parent. Duplicate IDs, missing parents, a
    // second root, ID zero, and capacity overflow return false without change.
    [[nodiscard]] bool add(TreeNodeId id, TreeNodeId parent, std::string text) {
        if (id == 0 || find_node(id) || nodes_.size() >= maximum_count_) return false;
        if (parent == 0) {
            if (root_ != 0) return false;
        } else if (!find_node(parent)) {
            return false;
        }
        nodes_.push_back(Node{id, parent, std::move(text), true, {}});
        if (parent == 0) root_ = id;
        else find_node(parent)->children.push_back(id);
        return true;
    }

    // Removes a node and its entire subtree. Missing IDs return false.
    [[nodiscard]] bool remove(TreeNodeId id) {
        const Node* node = find_node(id);
        if (!node) return false;
        // Recursive removal can invalidate pointers into nodes_.
        const TreeNodeId parent_id = node->parent;
        const auto descendants = node->children;
        for (TreeNodeId child : descendants) (void)remove(child);
        if (id == root_) root_ = 0;
        else if (Node* parent = find_node(parent_id)) erase_child(*parent, id);
        std::erase_if(nodes_, [id](const Node& candidate) { return candidate.id == id; });
        if (selected_ && !find_node(*selected_)) selected_.reset();
        return true;
    }

    // Moves an existing non-root subtree. Position is measured in the destination
    // children after removing the node from its previous parent. Invalid moves
    // leave the tree unchanged.
    [[nodiscard]] bool move_subtree(TreeNodeId id, TreeNodeId new_parent, std::size_t position) {
        Node* node = find_node(id);
        Node* destination = find_node(new_parent);
        if (!node || !destination || id == root_ || id == new_parent ||
            is_descendant(new_parent, id)) return false;
        const TreeNodeId old_parent = node->parent;
        const std::size_t destination_count = destination->children.size() - (old_parent == new_parent ? 1 : 0);
        if (position > destination_count) return false;

        // Reserve before detaching so allocation failure cannot lose the child.
        if (old_parent != new_parent) destination->children.reserve(destination_count + 1);
        erase_child(*find_node(old_parent), id);
        destination->children.insert(destination->children.begin() + position, id);
        node->parent = new_parent;

        if (selected_ && !is_visible(*selected_)) {
            TreeNodeId ancestor = new_parent;
            while (!is_visible(ancestor)) ancestor = find_node(ancestor)->parent;
            selected_ = ancestor;
        }
        return true;
    }

    [[nodiscard]] bool set_expanded(TreeNodeId id, bool expanded) noexcept {
        Node* node = find_node(id);
        if (!node) return false;
        node->expanded = expanded;
        if (!expanded && selected_ && is_descendant(*selected_, id)) selected_ = id;
        return true;
    }
    [[nodiscard]] bool expand(TreeNodeId id) noexcept { return set_expanded(id, true); }
    [[nodiscard]] bool collapse(TreeNodeId id) noexcept { return set_expanded(id, false); }

    [[nodiscard]] std::vector<TreeRow> visible_rows() const {
        std::vector<TreeRow> rows;
        if (root_ != 0) append_visible(root_, 0, rows);
        return rows;
    }

    [[nodiscard]] bool select(TreeNodeId id) noexcept {
        if (!find_node(id) || !is_visible(id)) return false;
        selected_ = id;
        return true;
    }
    void clear_selection() noexcept { selected_.reset(); }
    [[nodiscard]] std::optional<TreeNodeId> selection() const noexcept { return selected_; }

    // Navigation operates on visible rows. Up/down/home/end select a row;
    // left collapses or selects the parent; right expands or selects the first
    // child. With no selection, down/home select the first row and up/end the last.
    [[nodiscard]] bool navigate(TreeNavigation command) {
        const auto rows = visible_rows();
        if (rows.empty()) return false;
        auto current = rows.end();
        if (selected_) current = std::find_if(rows.begin(), rows.end(), [this](const TreeRow& row) {
            return row.id == *selected_;
        });
        if (command == TreeNavigation::left && current != rows.end()) {
            Node* node = find_node(current->id);
            if (node->expanded && !node->children.empty()) return collapse(node->id);
            if (node->parent != 0) return select(node->parent);
            return false;
        }
        if (command == TreeNavigation::right && current != rows.end()) {
            Node* node = find_node(current->id);
            if (!node->children.empty() && !node->expanded) return expand(node->id);
            if (node->expanded && !node->children.empty()) return select(node->children.front());
            return false;
        }
        if (command == TreeNavigation::up || command == TreeNavigation::down ||
            command == TreeNavigation::home || command == TreeNavigation::end) {
            std::size_t index = 0;
            if (command == TreeNavigation::home) index = 0;
            else if (command == TreeNavigation::end) index = rows.size() - 1;
            else if (current == rows.end()) index = command == TreeNavigation::down ? 0 : rows.size() - 1;
            else {
                index = static_cast<std::size_t>(current - rows.begin());
                if (command == TreeNavigation::up) { if (index == 0) return false; --index; }
                else { if (index + 1 == rows.size()) return false; ++index; }
            }
            selected_ = rows[index].id;
            return true;
        }
        return false;
    }

    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }
    [[nodiscard]] std::size_t maximum_count() const noexcept { return maximum_count_; }
    [[nodiscard]] bool contains(TreeNodeId id) const noexcept { return find_node(id) != nullptr; }

    static constexpr std::size_t default_maximum_count = 1'000'000;

private:
    struct Node {
        TreeNodeId id;
        TreeNodeId parent;
        std::string text;
        bool expanded;
        std::vector<TreeNodeId> children;
    };

    [[nodiscard]] Node* find_node(TreeNodeId id) noexcept {
        auto it = std::find_if(nodes_.begin(), nodes_.end(), [id](const Node& n) { return n.id == id; });
        return it == nodes_.end() ? nullptr : &*it;
    }
    [[nodiscard]] const Node* find_node(TreeNodeId id) const noexcept {
        auto it = std::find_if(nodes_.begin(), nodes_.end(), [id](const Node& n) { return n.id == id; });
        return it == nodes_.end() ? nullptr : &*it;
    }
    static void erase_child(Node& parent, TreeNodeId id) {
        parent.children.erase(std::remove(parent.children.begin(), parent.children.end(), id), parent.children.end());
    }
    [[nodiscard]] bool is_descendant(TreeNodeId candidate, TreeNodeId ancestor) const noexcept {
        const Node* node = find_node(candidate);
        while (node && node->parent != 0) {
            if (node->parent == ancestor) return true;
            node = find_node(node->parent);
        }
        return false;
    }
    [[nodiscard]] bool is_visible(TreeNodeId id) const noexcept {
        const Node* node = find_node(id);
        while (node) {
            if (node->id == root_) return true;
            const Node* parent = find_node(node->parent);
            if (!parent || !parent->expanded) return false;
            node = parent;
        }
        return false;
    }
    void append_visible(TreeNodeId id, std::size_t depth, std::vector<TreeRow>& rows) const {
        const Node* node = find_node(id);
        if (!node) return;
        rows.push_back({node->id, depth, node->text, node->expanded, !node->children.empty()});
        if (node->expanded) for (TreeNodeId child : node->children) append_visible(child, depth + 1, rows);
    }

    std::vector<Node> nodes_;
    TreeNodeId root_{};
    std::optional<TreeNodeId> selected_;
    std::size_t maximum_count_;
};

} // namespace cx::gpui
