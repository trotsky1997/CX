#include "asset_scene_resources.hpp"
#include "cpu_scene_rgba.hpp"

#include <cmath>
#include <utility>

namespace cx::gpui {

std::optional<AssetSceneResources> AssetSceneResources::load(
    const AssetPack& pack, const std::vector<SceneImageRequest>& images,
    const std::vector<SceneFontRequest>& fonts,
    std::vector<SceneResourceError>& errors, std::shared_ptr<ImageStore> store) {
    errors.clear();
    AssetSceneResources result;
    result.store_ = store ? std::move(store) : std::make_shared<ImageStore>();

    for (const auto& request : images) {
        if (request.name.empty() || result.images_.contains(request.name) || result.fonts_.contains(request.name)) {
            errors.push_back({SceneResourceErrorCode::duplicate_name, request.name,
                              "resource name is empty or already used"});
            continue;
        }
        const auto kind = pack.kind(request.asset_name);
        if (!kind) {
            errors.push_back({SceneResourceErrorCode::missing_asset, request.asset_name,
                              "image asset is missing"});
            continue;
        }
        if (*kind != AssetKind::image) {
            errors.push_back({SceneResourceErrorCode::wrong_asset_kind, request.asset_name,
                              "requested image asset is not an image"});
            continue;
        }
        auto owned = OwnedImage::from_asset(result.store_, pack, request.asset_name);
        if (!owned) {
            errors.push_back({SceneResourceErrorCode::invalid_asset, request.asset_name,
                              "image could not be decoded or stored"});
            continue;
        }
        result.images_.emplace(request.name, std::move(*owned));
    }

    for (const auto& request : fonts) {
        if (request.name.empty() || result.images_.contains(request.name) || result.fonts_.contains(request.name)) {
            errors.push_back({SceneResourceErrorCode::duplicate_name, request.name,
                              "resource name is empty or already used"});
            continue;
        }
        const auto kind = pack.kind(request.asset_name);
        if (!kind) {
            errors.push_back({SceneResourceErrorCode::missing_asset, request.asset_name,
                              "font descriptor asset is missing"});
            continue;
        }
        if (*kind != AssetKind::text) {
            errors.push_back({SceneResourceErrorCode::wrong_asset_kind, request.asset_name,
                              "font descriptor asset is not text"});
            continue;
        }
        const auto descriptor = pack.text(request.asset_name);
        if (!descriptor || descriptor->empty()) {
            errors.push_back({SceneResourceErrorCode::invalid_asset, request.asset_name,
                              "font descriptor is empty or contains NUL"});
            continue;
        }
        result.fonts_.emplace(request.name, FontDescriptor{request.name, std::string(*descriptor)});
    }

    if (!errors.empty()) return std::nullopt;
    return result;
}

const OwnedImage* AssetSceneResources::image(std::string_view name) const noexcept {
    const auto found = images_.find(std::string(name));
    return found == images_.end() ? nullptr : &found->second;
}

const FontDescriptor* AssetSceneResources::font(std::string_view name) const noexcept {
    const auto found = fonts_.find(std::string(name));
    return found == fonts_.end() ? nullptr : &found->second;
}

bool AssetSceneResources::draw_image(Scene& scene, std::string_view name,
                                     Rect bounds, float opacity) const {
    const auto* resource = image(name);
    if (!resource || !std::isfinite(opacity)) return false;
    return scene.image_owned({bounds, resource->id(), std::clamp(opacity, 0.0f, 1.0f)},
                             resource->store(), resource->lease());
}

bool AssetSceneResources::draw_text(Scene& scene, std::string_view font_name,
                                    Point position, std::string text, Color color,
                                    float size) const {
    if (!font(font_name) || !std::isfinite(size) || size <= 0.0f) return false;
    return scene.text({position, std::move(text), color, size});
}

bool AssetSceneResources::draw_rect(Scene& scene, Rect bounds, Color color,
                                    float radius) const {
    if (!std::isfinite(radius) || radius < 0.0f) return false;
    return scene.rect({bounds, color, radius});
}

bool AssetSceneResources::image_snapshot(std::string_view name,std::uint32_t width,
    std::uint32_t height,Color background,Image& output,std::string& error) const {
    Scene frame(1);
    if(!draw_image(frame,name,{0,0,static_cast<float>(width),static_cast<float>(height)})) {
        error="Named image resource is unavailable"; return false;
    }
    return render_cpu_scene_rgba(frame,*store_,width,height,background,output,error);
}

} // namespace cx::gpui
