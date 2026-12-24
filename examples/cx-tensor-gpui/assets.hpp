// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/gpui/asset_manifest.hpp>
#include <stdexcept>
namespace cx_tensor_gpui_example {
inline std::shared_ptr<cx::gpui::AssetManifest> application_assets() {
    cx::gpui::AssetPack pack(4096,8);
    // A small real PPM asset. No working-directory or ambient filesystem lookup.
    constexpr char image[]="P6\n2 2\n255\n\x38\xad\xeb\x90\xd8\x54\xff\xc3\x55\x98\x82\xe8";
    const auto image_bytes=std::as_bytes(std::span(image,sizeof(image)-1));
    if(!pack.add_image("brand.ppm",image_bytes) ||
       !pack.add_text("tensor.cxui","CXUI 1\nimage\tbrand\tbrand.ppm\nscene\ttensor\tbrand\tbrand\n"))
        throw std::runtime_error("Could not construct the embedded application asset pack");
    std::vector<cx::gpui::ManifestError> errors;
    auto manifest=cx::gpui::AssetManifest::load(pack,"tensor.cxui",errors);
    if(!manifest) throw std::runtime_error(errors.empty()?"Loading the asset manifest failed":errors.front().message);
    return std::make_shared<cx::gpui::AssetManifest>(std::move(*manifest));
}
} // namespace cx_tensor_gpui_example
