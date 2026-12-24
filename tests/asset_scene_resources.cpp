#include "../support/cx/gpui/asset_scene_resources.hpp"

#include <cassert>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {
std::vector<std::byte> ppm() {
    const unsigned char bytes[] = {'P','6','\n','1',' ','1','\n','2','5','5','\n', 255, 0, 0};
    std::vector<std::byte> result;
    for (auto value : bytes) result.push_back(static_cast<std::byte>(value));
    return result;
}
}

int main() {
    AssetPack pack;
    const auto encoded = ppm();
    assert(pack.add_image("logo", encoded));
    assert(pack.add_text("font-ui", "family=Sans;weight=400"));
    assert(pack.add_text("bad-font", std::string_view{}));

    std::vector<SceneResourceError> errors;
    auto loaded = AssetSceneResources::load(
        pack, {{"brand", "logo"}}, {{"ui", "font-ui"}}, errors);
    assert(loaded && errors.empty());
    assert(loaded->image("brand") && loaded->font("ui"));
    const auto id = loaded->image("brand")->id();
    const auto retained_store = loaded->image_store();

    Scene scene;
    assert(loaded->draw_image(scene, "brand", {1, 2, 10, 10}));
    assert(loaded->draw_text(scene, "ui", {2, 3}, "hello", {0, 0, 0, 255}));
    assert(loaded->draw_rect(scene, {0, 0, 20, 20}, {255, 255, 255, 255}));
    loaded.reset();
    assert(retained_store->find(id));
    assert(scene.commands().size() == 3);
    assert(std::holds_alternative<DrawImage>(scene.commands()[0]));
    scene.clear();
    assert(!retained_store->find(id));

    auto missing = AssetSceneResources::load(pack, {{"x", "nope"}}, {}, errors);
    assert(!missing && errors.size() == 1);
    assert(errors[0].code == SceneResourceErrorCode::missing_asset);

    auto invalid = AssetSceneResources::load(pack, {}, {{"broken", "bad-font"}}, errors);
    assert(!invalid && errors.size() == 1);
    assert(errors[0].code == SceneResourceErrorCode::invalid_asset);

    Scene constrained(0);
    auto valid = AssetSceneResources::load(pack, {{"brand", "logo"}}, {}, errors);
    assert(valid && !valid->draw_image(constrained, "brand", {0, 0, 1, 1}));
    Image pixels{};
    std::string raster_error;
    assert(valid->image_snapshot("brand",2,2,{0,0,0,255},pixels,raster_error));
    assert(pixels.width==2 && pixels.height==2 && pixels.rgba.size()==16);
    assert(pixels.rgba[0]==std::byte{255} && pixels.rgba[1]==std::byte{0});
    valid.reset();
    assert(pixels.rgba[0]==std::byte{255}); // Independent owning output.
}
