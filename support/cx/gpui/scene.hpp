#pragma once

#include "geometry.hpp"
#include "image.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cx::gpui {

struct DrawRect {
    Rect bounds;
    Color color;
    float radius{};
};

struct DrawText {
    Point position;
    std::string text;
    Color color;
    float size{14};
};

struct DrawImage {
    Rect bounds;
    std::uint64_t image;
    float opacity{1};
};

struct PushClip {
    Rect bounds;
};

struct PopClip {};

using SceneTextCommand = DrawText;
using DrawCommand = std::variant<DrawRect, SceneTextCommand, DrawImage, PushClip, PopClip>;

class Scene {
public:
    explicit Scene(std::size_t max_commands = 65536)
        : max_commands_(max_commands) {
        commands_.reserve(max_commands_);
    }

    [[nodiscard]] bool rect(DrawRect value) {
        return append(std::move(value));
    }

    [[nodiscard]] bool text(DrawText value) {
        return append(std::move(value));
    }

    [[nodiscard]] bool image(DrawImage value) {
        return append(std::move(value));
    }
    // Retain the allocation and store for the complete frame snapshot.
    [[nodiscard]] bool image_owned(DrawImage value,std::shared_ptr<const ImageStore> store,
                                   std::shared_ptr<const void> lease) {
        if(!store || !lease || !store->find(value.image) || commands_.size()>=max_commands_ ||
           (image_store_ && image_store_.get()!=store.get())) return false;
        resources_.push_back(std::move(lease));
        try { commands_.emplace_back(std::move(value)); }
        catch(...) { resources_.pop_back(); throw; }
        image_store_=std::move(store); return true;
    }
    [[nodiscard]] const ImageStore* owned_image_store() const noexcept { return image_store_.get(); }

    [[nodiscard]] bool push_clip(Rect bounds) {
        if (commands_.size() >= max_commands_) {
            return false;
        }
        commands_.emplace_back(PushClip{bounds});
        ++clip_depth_;
        return true;
    }

    [[nodiscard]] bool pop_clip() {
        if (clip_depth_ == 0 || commands_.size() >= max_commands_) {
            return false;
        }
        commands_.emplace_back(PopClip{});
        --clip_depth_;
        return true;
    }

    [[nodiscard]] std::span<const DrawCommand> commands() const noexcept {
        return commands_;
    }

    [[nodiscard]] bool complete() const noexcept {
        return clip_depth_ == 0;
    }

    void clear() noexcept {
        commands_.clear();
        resources_.clear(); image_store_.reset();
        clip_depth_ = 0;
    }

private:
    template <typename T>
    [[nodiscard]] bool append(T value) {
        if (commands_.size() >= max_commands_) {
            return false;
        }
        commands_.emplace_back(std::move(value));
        return true;
    }

    std::size_t max_commands_;
    std::size_t clip_depth_{};
    std::vector<DrawCommand> commands_;
    std::shared_ptr<const ImageStore> image_store_;
    std::vector<std::shared_ptr<const void>> resources_;
};

} // namespace cx::gpui
