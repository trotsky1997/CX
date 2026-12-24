#pragma once

#include "asset_pack.hpp"
#include "owned_image_element.hpp"
#include "scene.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::gpui {

// A font descriptor is an application-owned text asset. Scene's current
// DrawText command has no font handle, so descriptors are retained and
// validated here for callers that select/render fonts in a higher layer.
struct FontDescriptor {
    std::string name;
    std::string value;
};

enum class SceneResourceErrorCode : std::uint8_t {
    missing_asset,
    wrong_asset_kind,
    invalid_asset,
    duplicate_name,
    scene_rejected
};

struct SceneResourceError {
    SceneResourceErrorCode code{};
    std::string asset;
    std::string message;
};

struct SceneImageRequest {
    std::string name;
    std::string asset_name;
};

struct SceneFontRequest {
    std::string name;
    std::string asset_name;
};

// Resolves only explicitly requested assets from an already-owned AssetPack.
// The pack is read synchronously; decoded pixels and descriptor strings are
// copied into this resource object's ownership.
class AssetSceneResources {
public:
    [[nodiscard]] static std::optional<AssetSceneResources> load(
        const AssetPack& pack,
        const std::vector<SceneImageRequest>& images,
        const std::vector<SceneFontRequest>& fonts,
        std::vector<SceneResourceError>& errors,
        std::shared_ptr<ImageStore> store = {});

    [[nodiscard]] const OwnedImage* image(std::string_view name) const noexcept;
    [[nodiscard]] const FontDescriptor* font(std::string_view name) const noexcept;
    [[nodiscard]] std::shared_ptr<ImageStore> image_store() const noexcept { return store_; }

    // Appends an owned image draw command; its scene snapshot retains the
    // decoded allocation after this resource object is destroyed.
    [[nodiscard]] bool draw_image(Scene& scene, std::string_view name,
                                  Rect bounds, float opacity = 1.0f) const;
    [[nodiscard]] bool draw_text(Scene& scene, std::string_view font_name,
                                 Point position, std::string text, Color color,
                                 float size = 14.0f) const;
    [[nodiscard]] bool draw_rect(Scene& scene, Rect bounds, Color color,
                                 float radius = 0.0f) const;
    // Owns a CPU-rendered image snapshot, usable without a native window.
    // The named image is stretched to the requested pixel rectangle. No text
    // or font rendering is implied; output remains intact on failure.
    [[nodiscard]] bool image_snapshot(std::string_view name,std::uint32_t width,
        std::uint32_t height,Color background,Image& output,std::string& error) const;

private:
    std::shared_ptr<ImageStore> store_;
    std::unordered_map<std::string, OwnedImage> images_;
    std::unordered_map<std::string, FontDescriptor> fonts_;
};

} // namespace cx::gpui
