#pragma once

#include "scene.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace cx::gpui {

using LayerId = std::uint64_t;

// Commands are authored in layer-local coordinates. The layer's bounds origin
// is added to every draw and clip rectangle during flattening.
struct Layer {
    LayerId id{};
    int z_index{};
    Rect bounds{};
    bool modal{};
    bool pointer_pass_through{};
    bool clip{};
    std::vector<DrawCommand> commands;
};

struct LayerHit {
    LayerId id{};
    Point local_position{};
    bool modal{};
};

class LayerStack {
public:
    [[nodiscard]] bool add(Layer layer) {
        if (layer.id == 0 || find(layer.id) != layers_.end()) return false;
        layers_.push_back(std::move(layer));
        return true;
    }

    [[nodiscard]] bool erase(LayerId id) {
        const auto it = find(id);
        if (it == layers_.end()) return false;
        layers_.erase(it);
        return true;
    }

    [[nodiscard]] Layer* get(LayerId id) noexcept {
        const auto it = find(id);
        return it == layers_.end() ? nullptr : &*it;
    }

    [[nodiscard]] const Layer* get(LayerId id) const noexcept {
        const auto it = find(id);
        return it == layers_.end() ? nullptr : &*it;
    }

    [[nodiscard]] std::span<const Layer> layers() const noexcept { return layers_; }

    // Highest z-index wins; insertion order breaks ties in favor of the later
    // layer. A modal layer blocks hits behind it even when its bounds miss.
    [[nodiscard]] LayerHit hit_test(Point point) const noexcept {
        const Layer* top_modal = nullptr;
        const Layer* hit = nullptr;
        for (const auto& layer : layers_) {
            if (layer.modal && (!top_modal || above(layer, *top_modal))) top_modal = &layer;
            if (!layer.pointer_pass_through && contains(layer.bounds, point) &&
                (!hit || above(layer, *hit))) hit = &layer;
        }
        if (top_modal && (!hit || !above(*hit, *top_modal))) {
            if (contains(top_modal->bounds, point) && !top_modal->pointer_pass_through)
                return {top_modal->id, {point.x - top_modal->bounds.x, point.y - top_modal->bounds.y}, true};
            return {top_modal->id, {}, true};
        }
        if (!hit) return {};
        return {hit->id, {point.x - hit->bounds.x, point.y - hit->bounds.y}, hit->modal};
    }

    // Appends layers in ascending z order, preserving insertion order for ties.
    // A failed Scene append stops immediately; any opened layer clip is closed
    // when capacity permits, so the caller can inspect Scene::complete().
    [[nodiscard]] bool flatten(Scene& scene) const {
        std::vector<const Layer*> ordered;
        ordered.reserve(layers_.size());
        for (const auto& layer : layers_) ordered.push_back(&layer);
        std::stable_sort(ordered.begin(), ordered.end(),
                         [](const Layer* a, const Layer* b) { return a->z_index < b->z_index; });
        for (const Layer* layer : ordered) {
            const Point offset{layer->bounds.x, layer->bounds.y};
            if (layer->clip && !scene.push_clip(translated(layer->bounds, {}))) return false;
            for (const auto& command : layer->commands) {
                bool ok = std::visit([&](const auto& value) -> bool {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, DrawRect>) { auto v = value; v.bounds = translated(v.bounds, offset); return scene.rect(std::move(v)); }
                    else if constexpr (std::is_same_v<T, SceneTextCommand>) { auto v = value; v.position.x += offset.x; v.position.y += offset.y; return scene.text(std::move(v)); }
                    else if constexpr (std::is_same_v<T, DrawImage>) { auto v = value; v.bounds = translated(v.bounds, offset); return scene.image(std::move(v)); }
                    else if constexpr (std::is_same_v<T, PushClip>) return scene.push_clip(translated(value.bounds, offset));
                    else return scene.pop_clip();
                }, command);
                if (!ok) { if (layer->clip) (void)scene.pop_clip(); return false; }
            }
            if (layer->clip && !scene.pop_clip()) return false;
        }
        return true;
    }

private:
    using Iterator = std::vector<Layer>::iterator;
    using ConstIterator = std::vector<Layer>::const_iterator;
    [[nodiscard]] Iterator find(LayerId id) noexcept { return std::find_if(layers_.begin(), layers_.end(), [id](const Layer& l) { return l.id == id; }); }
    [[nodiscard]] ConstIterator find(LayerId id) const noexcept { return std::find_if(layers_.begin(), layers_.end(), [id](const Layer& l) { return l.id == id; }); }
    [[nodiscard]] static bool above(const Layer& a, const Layer& b) noexcept { return a.z_index > b.z_index; }
    std::vector<Layer> layers_;
};

} // namespace cx::gpui
