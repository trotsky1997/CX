// SPDX-License-Identifier: Apache-2.0
#include "asset_manifest.hpp"

#include <array>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cx::gpui {
namespace {

void report(std::vector<ManifestError>& errors, std::size_t line, std::string message) {
    errors.push_back({line, std::move(message)});
}

// Split without allocating or silently discarding extra fields.
bool fields(std::string_view line, std::array<std::string_view, 4>& out,
            std::size_t& count) noexcept {
    count = 0;
    for (;;) {
        if (count == out.size()) return false;
        const auto tab = line.find('\t');
        out[count++] = line.substr(0, tab);
        if (tab == std::string_view::npos) return true;
        line.remove_prefix(tab + 1);
    }
}

} // namespace

bool AssetManifest::valid_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > max_name_bytes) return false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= name.size(); ++i) {
        if (i == name.size() || name[i] == '/') {
            const auto part = name.substr(start, i - start);
            if (part.empty() || part == "." || part == "..") return false;
            start = i + 1;
        } else {
            const auto c = static_cast<unsigned char>(name[i]);
            if (c < 0x21 || c > 0x7e || c == '\\' || c == ':') return false;
        }
    }
    return true;
}

std::optional<AssetManifest> AssetManifest::load(
    const AssetPack& pack, std::string_view manifest_asset,
    std::vector<ManifestError>& errors, std::shared_ptr<ImageStore> store) {
    errors.clear();
    if (!valid_name(manifest_asset)) {
        report(errors, 0, "Invalid manifest asset name");
        return std::nullopt;
    }
    const auto text = pack.text(manifest_asset);
    if (!text || text->size() > max_manifest_bytes) {
        report(errors, 0, "Manifest is missing, is not text, or exceeds the size limit");
        return std::nullopt;
    }
    std::string_view remaining = *text;
    std::vector<ManifestResource> resources;
    std::vector<ManifestBinding> bindings;
    std::size_t line_number = 0;
    bool header = false;
    while (!remaining.empty()) {
        const auto end = remaining.find('\n');
        auto line = remaining.substr(0, end);
        if (end == std::string_view::npos) remaining = {};
        else remaining.remove_prefix(end + 1);
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!header) {
            if (line != "CXUI 1") {
                report(errors, line_number, "Expected CXUI 1 header");
                return std::nullopt;
            }
            header = true;
            continue;
        }
        if (line.empty()) continue;
        std::array<std::string_view, 4> f{};
        std::size_t count = 0;
        if (!fields(line, f, count)) {
            report(errors, line_number, "Too many fields");
            return std::nullopt;
        }
        if (f[0] == "scene") {
            if (count != 4 || bindings.size() >= max_bindings) {
                report(errors, line_number, "Invalid scene record or binding limit exceeded");
                return std::nullopt;
            }
            bindings.push_back({std::string(f[1]), std::string(f[2]), std::string(f[3])});
        } else {
            ManifestResourceKind kind{};
            if (f[0] == "image") kind = ManifestResourceKind::image;
            else if (f[0] == "font") kind = ManifestResourceKind::font;
            else if (f[0] == "shader") kind = ManifestResourceKind::shader;
            else {
                report(errors, line_number, "Unknown record kind");
                return std::nullopt;
            }
            if (count != 3 || resources.size() >= max_resources) {
                report(errors, line_number, "Invalid resource record or resource limit exceeded");
                return std::nullopt;
            }
            resources.push_back({kind, std::string(f[1]), std::string(f[2])});
        }
    }
    if (!header) {
        report(errors, 0, "Empty manifest");
        return std::nullopt;
    }
    return load(pack, resources, bindings, errors, std::move(store));
}

std::optional<AssetManifest> AssetManifest::load(
    const AssetPack& pack, std::span<const ManifestResource> resources,
    std::span<const ManifestBinding> bindings, std::vector<ManifestError>& errors,
    std::shared_ptr<ImageStore> store) {
    errors.clear();
    if (resources.size() > max_resources || bindings.size() > max_bindings) {
        report(errors, 0, "Manifest record limit exceeded");
        return std::nullopt;
    }
    AssetManifest result;
    std::unordered_map<std::string, std::size_t> names;
    std::unordered_set<std::string> bound_names;
    std::vector<SceneImageRequest> images;
    std::vector<SceneFontRequest> fonts;
    for (const auto& r : resources) {
        if (!valid_name(r.name) || !valid_name(r.asset_name)) {
            report(errors, 0, "Invalid resource identity: " + r.name);
            continue;
        }
        if (!names.emplace(r.name, result.resources_.size()).second) {
            report(errors, 0, "Duplicate resource: " + r.name);
            continue;
        }
        const auto kind = pack.kind(r.asset_name);
        if (!kind) {
            report(errors, 0, "Missing asset: " + r.asset_name);
            continue;
        }
        switch (r.kind) {
        case ManifestResourceKind::image:
            if (*kind != AssetKind::image) report(errors, 0, "Expected image: " + r.asset_name);
            else images.push_back({r.name, r.asset_name});
            break;
        case ManifestResourceKind::font:
            if (!pack.text(r.asset_name)) report(errors, 0, "Expected font text: " + r.asset_name);
            else fonts.push_back({r.name, r.asset_name});
            break;
        case ManifestResourceKind::shader: {
            const auto value = pack.text(r.asset_name);
            if (!value) report(errors, 0, "Expected shader metadata text: " + r.asset_name);
            else result.shaders_.push_back({r.name, r.asset_name, std::string(*value)});
            break;
        }
        default:
            report(errors, 0, "Invalid resource kind: " + r.name);
            break;
        }
        result.resources_.push_back(r);
    }
    // Do not resolve references until every resource declaration is valid.
    if (!errors.empty()) return std::nullopt;
    for (const auto& b : bindings) {
        if (!valid_name(b.scene) || !valid_name(b.name) || !valid_name(b.resource)) {
            report(errors, 0, "Invalid scene binding: " + b.name);
            continue;
        }
        // NUL cannot occur in a valid identity, so this encoding is unambiguous.
        auto key = b.scene;
        key.push_back('\0');
        key += b.name;
        if (!bound_names.insert(std::move(key)).second) {
            report(errors, 0, "Duplicate scene binding: " + b.scene + "/" + b.name);
            continue;
        }
        if (!names.contains(b.resource)) {
            report(errors, 0, "Missing resource: " + b.resource);
            continue;
        }
        result.bindings_.push_back(b);
    }
    if (!errors.empty()) return std::nullopt;
    std::vector<SceneResourceError> scene_errors;
    result.scene_ = AssetSceneResources::load(pack, images, fonts, scene_errors, std::move(store));
    if (!result.scene_) {
        for (const auto& error : scene_errors)
            report(errors, 0, error.asset + ": " + error.message);
        if (errors.empty()) report(errors, 0, "Scene resource loading failed");
        return std::nullopt;
    }
    return result;
}

const ManifestResource* AssetManifest::resource(std::string_view name) const noexcept {
    for (const auto& r : resources_) if (r.name == name) return &r;
    return nullptr;
}

const ManifestResource* AssetManifest::resolve(std::string_view scene,
                                              std::string_view local_name) const noexcept {
    for (const auto& b : bindings_)
        if (b.scene == scene && b.name == local_name) return resource(b.resource);
    return nullptr;
}

const OwnedImage* AssetManifest::scene_image(std::string_view scene,
                                              std::string_view local_name) const noexcept {
    const auto* r = resolve(scene, local_name);
    return r && r->kind == ManifestResourceKind::image && scene_ ? scene_->image(r->name) : nullptr;
}

const FontDescriptor* AssetManifest::scene_font(std::string_view scene,
                                                std::string_view local_name) const noexcept {
    const auto* r = resolve(scene, local_name);
    return r && r->kind == ManifestResourceKind::font && scene_ ? scene_->font(r->name) : nullptr;
}

const ShaderDescriptor* AssetManifest::scene_shader(std::string_view scene,
                                                    std::string_view local_name) const noexcept {
    const auto* r = resolve(scene, local_name);
    if (!r || r->kind != ManifestResourceKind::shader) return nullptr;
    for (const auto& shader : shaders_) if (shader.name == r->name) return &shader;
    return nullptr;
}

bool AssetManifest::draw_image(Scene& scene, std::string_view scene_name,
                               std::string_view local_name, Rect bounds, float opacity) const {
    const auto* r = resolve(scene_name, local_name);
    return r && r->kind == ManifestResourceKind::image && scene_ &&
           scene_->draw_image(scene, r->name, bounds, opacity);
}

bool AssetManifest::draw_text(Scene& scene, std::string_view scene_name,
                              std::string_view local_name, Point position, std::string text,
                              Color color, float size) const {
    const auto* r = resolve(scene_name, local_name);
    return r && r->kind == ManifestResourceKind::font && scene_ &&
           scene_->draw_text(scene, r->name, position, std::move(text), color, size);
}

} // namespace cx::gpui
