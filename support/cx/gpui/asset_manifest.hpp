// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "asset_scene_resources.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

enum class ManifestResourceKind : std::uint8_t { image, font, shader };

// Application-owned projection of a resource declaration. asset_name is an
// exact, case-sensitive AssetPack key. It is never interpreted as a disk path.
struct ManifestResource {
    ManifestResourceKind kind{};
    std::string name;
    std::string asset_name;
};

// A scene binds a local resource name to a manifest resource name.
struct ManifestBinding {
    std::string scene;
    std::string name;
    std::string resource;
};

struct ManifestError {
    std::size_t line{}; // One-based for text manifests, zero for record inputs.
    std::string message;
};

// Shader metadata is opaque application text. Loading never compiles or runs it.
struct ShaderDescriptor {
    std::string name;
    std::string asset_name;
    std::string value;
};

class AssetManifest {
public:
    static constexpr std::size_t max_name_bytes = 255;
    static constexpr std::size_t max_resources = 4096;
    static constexpr std::size_t max_bindings = 65536;
    static constexpr std::size_t max_manifest_bytes = 4u * 1024u * 1024u;

    // Relative, case-sensitive pack identities. Empty segments, dot segments,
    // backslashes, colons, whitespace and non-ASCII bytes are rejected.
    [[nodiscard]] static bool valid_name(std::string_view name) noexcept;

    // The manifest is a text asset in the supplied pack. Format:
    // CXUI 1\n
    // image<TAB>name<TAB>asset_name\n
    // font<TAB>name<TAB>asset_name\n
    // shader<TAB>name<TAB>asset_name\n
    // scene<TAB>scene_name<TAB>local_name<TAB>resource_name\n
    // LF and CRLF are accepted. Empty lines after the header are ignored.
    [[nodiscard]] static std::optional<AssetManifest> load(
        const AssetPack& pack, std::string_view manifest_asset,
        std::vector<ManifestError>& errors, std::shared_ptr<ImageStore> store = {});

    // Entry point for callers projecting cx-model declarations into records.
    // All inputs are copied or decoded during the call. Forward references work.
    [[nodiscard]] static std::optional<AssetManifest> load(
        const AssetPack& pack, std::span<const ManifestResource> resources,
        std::span<const ManifestBinding> bindings,
        std::vector<ManifestError>& errors, std::shared_ptr<ImageStore> store = {});

    [[nodiscard]] const ManifestResource* resource(std::string_view name) const noexcept;
    [[nodiscard]] const ManifestResource* resolve(
        std::string_view scene, std::string_view local_name) const noexcept;
    [[nodiscard]] const OwnedImage* scene_image(
        std::string_view scene, std::string_view local_name) const noexcept;
    [[nodiscard]] const FontDescriptor* scene_font(
        std::string_view scene, std::string_view local_name) const noexcept;
    [[nodiscard]] const ShaderDescriptor* scene_shader(
        std::string_view scene, std::string_view local_name) const noexcept;
    [[nodiscard]] bool draw_image(Scene& scene, std::string_view scene_name,
        std::string_view local_name, Rect bounds, float opacity = 1.0f) const;
    [[nodiscard]] bool draw_text(Scene& scene, std::string_view scene_name,
        std::string_view local_name, Point position, std::string text,
        Color color, float size = 14.0f) const;

    [[nodiscard]] const AssetSceneResources& scene_resources() const noexcept { return *scene_; }

private:
    AssetManifest() = default;
    std::vector<ManifestResource> resources_;
    std::vector<ManifestBinding> bindings_;
    std::vector<ShaderDescriptor> shaders_;
    std::optional<AssetSceneResources> scene_;
};

} // namespace cx::gpui
