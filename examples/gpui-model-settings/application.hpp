// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/gpui_model.hpp>
#include <cx/gpui/asset_scene_resources.hpp>
#include <cx/gpui/cpu_scene_rgba.hpp>
#include <array>

namespace preferences_example {
using namespace cx::gpui;
inline constexpr std::string_view schema_source=R"(
@0xded1c0decafef00d;
struct Preferences {
  compiler @0 :Text;
  jobs @1 :UInt16;
  formatOnSave @2 :Bool;
  scale @3 :Float64;
  workspace @4 :Text;
}
)";
struct Application {
    std::shared_ptr<CapnpSettingsModel> model;
    std::shared_ptr<AssetSceneResources> resources;
    Image rgba_preview;              // Owns CPU scene output independently.
    OwnedImage preview;              // Normal Scene/renderer resource lease.
};
inline std::expected<Application,std::string> open(cx::Bytes explicit_message={}) {
    namespace cap=cx::model::capnp;
    auto parsed=cap::schema::parse(schema_source);
    if(!parsed) return std::unexpected(parsed.error().message);
    auto layout=cap::schema::layout_document(*parsed);
    if(!layout) return std::unexpected(layout.error().message);
    cx::Buffer initial;
    if(explicit_message.empty()) {
        auto data=cx::json::parse(R"({"compiler":"cxc","jobs":4,"formatOnSave":true,"scale":1.0,"workspace":"kept outside the editable field selection"})");
        if(!data) return std::unexpected(std::string(data.error().message));
        auto encoded=cap::dynamic::encode(*data,*layout,"Preferences");
        if(!encoded) return std::unexpected(encoded.error().message);
        initial=std::move(*encoded);
    } else initial=cx::Buffer::copy(explicit_message);
    auto model=CapnpSettingsModel::create(initial.bytes(),std::move(*layout),"Preferences",{
        {"compiler","Compiler",{std::string("compiler")}},
        {"jobs","Build jobs",{std::string("jobs")}},
        {"format","Format on save",{std::string("formatOnSave")}},
        {"scale","UI scale",{std::string("scale")}}
    });
    if(!model) return std::unexpected(model.error().path+": "+model.error().message);
    AssetPack pack;
    std::string encoded_image="P6\n2 2\n255\n";
    const std::array rgb_pixels={char(36),char(138),char(210),char(47),char(181),char(128),
                         char(235),char(176),char(58),char(142),char(91),char(205)};
    encoded_image.append(rgb_pixels.data(),rgb_pixels.size());
    if(!pack.add_image("preferences.ppm",std::as_bytes(std::span(encoded_image.data(),encoded_image.size()))))
        return std::unexpected("Could not retain the explicit embedded image asset");
    std::vector<SceneResourceError> errors;
    auto assets=AssetSceneResources::load(pack,{{"brand","preferences.ppm"}},{},errors);
    if(!assets) return std::unexpected(errors.empty()?"Asset load failed":errors.front().message);
    Image pixels{};
    std::string error;
    if(!assets->image_snapshot("brand",56,56,rgb(0x18202b),pixels,error))
        return std::unexpected(error);
    auto owned=OwnedImage::create(assets->image_store(),pixels.width,pixels.height,pixels.rgba);
    if(!owned) return std::unexpected("Could not retain the owning CPU-rendered image");
    return Application{*model,std::make_shared<AssetSceneResources>(std::move(*assets)),
                       std::move(pixels),std::move(*owned)};
}
} // namespace preferences_example
