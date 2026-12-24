#pragma once

#include "geometry.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace cx::gpui {

using EntityId = std::uint64_t;

struct Entity {
    EntityId id{};
    EntityId parent{};
    Rect bounds{};
    bool visible{true};
    bool enabled{true};
};

class EntityTree {
public:
    explicit EntityTree(std::size_t maximum_count = default_maximum_count)
        : maximum_count_(maximum_count) {}

    [[nodiscard]] std::optional<EntityId> create(EntityId parent = 0) {
        if (entities_.size() >= maximum_count_ ||
            next_id_ == 0 || next_id_ == std::numeric_limits<EntityId>::max()) {
            return std::nullopt;
        }
        if (parent != 0 && find(parent) == nullptr) {
            return std::nullopt;
        }
        if (parent == 0 && root_ != 0) {
            return std::nullopt;
        }
        const EntityId id = next_id_++;
        entities_.push_back(Node{Entity{id, parent, {}, true, true}, {}});
        if (parent == 0) {
            root_ = id;
        } else {
            find_node(parent)->children.push_back(id);
        }
        return id;
    }

    [[nodiscard]] bool set_bounds(EntityId id, Rect bounds) noexcept {
        auto* entity = find_mutable(id);
        if (!entity) return false;
        entity->bounds = bounds;
        return true;
    }

    [[nodiscard]] bool set_visible(EntityId id, bool visible) noexcept {
        auto* entity = find_mutable(id);
        if (!entity) return false;
        entity->visible = visible;
        return true;
    }

    [[nodiscard]] bool set_enabled(EntityId id, bool enabled) noexcept {
        auto* entity = find_mutable(id);
        if (!entity) return false;
        entity->enabled = enabled;
        return true;
    }

    [[nodiscard]] bool reparent(EntityId id, EntityId new_parent) {
        auto* node = find_node(id);
        if (!node || id == new_parent || (new_parent != 0 && !find(new_parent))) return false;
        if (id == root_ && new_parent != 0) return false;
        if (id != root_ && new_parent == 0) return false;
        for (EntityId cursor = new_parent; cursor != 0;) {
            if (cursor == id) return false;
            const auto* ancestor = find(cursor);
            if (!ancestor) return false;
            cursor = ancestor->parent;
        }
        if (node->entity.parent == new_parent) return true;
        auto* old_parent = find_node(node->entity.parent);
        if (!old_parent) return false;
        std::erase(old_parent->children, id);
        node->entity.parent = new_parent;
        find_node(new_parent)->children.push_back(id);
        return true;
    }

    [[nodiscard]] bool remove(EntityId id) {
        auto* node = find_node(id);
        if (!node) return false;
        const auto descendants = node->children;
        for (EntityId child : descendants) remove(child);
        if (id == root_) {
            root_ = 0;
        } else if (auto* parent = find_node(node->entity.parent)) {
            std::erase(parent->children, id);
        }
        std::erase_if(entities_, [id](const Node& candidate) { return candidate.entity.id == id; });
        return true;
    }

    [[nodiscard]] const Entity* find(EntityId id) const noexcept {
        const auto* node = find_node(id);
        return node ? &node->entity : nullptr;
    }

    [[nodiscard]] std::vector<EntityId> children(EntityId id) const {
        const auto* node = find_node(id);
        return node ? node->children : std::vector<EntityId>{};
    }

    [[nodiscard]] std::optional<EntityId> hit_test(Point point) const noexcept {
        return hit_test_node(root_, point, true);
    }

    [[nodiscard]] std::size_t size() const noexcept { return entities_.size(); }
    [[nodiscard]] std::size_t maximum_count() const noexcept { return maximum_count_; }

    static constexpr std::size_t default_maximum_count = 1'000'000;

private:
    struct Node {
        Entity entity;
        std::vector<EntityId> children;
    };

    [[nodiscard]] Node* find_node(EntityId id) noexcept {
        auto it = std::find_if(entities_.begin(), entities_.end(),
            [id](const Node& node) { return node.entity.id == id; });
        return it == entities_.end() ? nullptr : &*it;
    }
    [[nodiscard]] const Node* find_node(EntityId id) const noexcept {
        auto it = std::find_if(entities_.begin(), entities_.end(),
            [id](const Node& node) { return node.entity.id == id; });
        return it == entities_.end() ? nullptr : &*it;
    }
    [[nodiscard]] Entity* find_mutable(EntityId id) noexcept {
        auto* node = find_node(id);
        return node ? &node->entity : nullptr;
    }

    [[nodiscard]] std::optional<EntityId> hit_test_node(EntityId id, Point point,
                                                         bool ancestors_active) const noexcept {
        if (id == 0) return std::nullopt;
        const auto* node = find_node(id);
        if (!node || !ancestors_active || !node->entity.visible || !node->entity.enabled ||
            !contains(node->entity.bounds, point)) return std::nullopt;
        for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
            if (auto hit = hit_test_node(*it, point, true)) return hit;
        }
        return id;
    }

    std::vector<Node> entities_;
    EntityId root_{};
    EntityId next_id_{1};
    std::size_t maximum_count_;
};

} // namespace cx::gpui
