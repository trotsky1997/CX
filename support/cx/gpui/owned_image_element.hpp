#pragma once

#include "asset_pack.hpp"
#include "image_decode.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>

namespace cx::gpui {

// One allocation pins its store entry. The last caller, Element or Scene
// snapshot owner releases its pixels and byte budget on the UI owner thread.
class OwnedImage {
public:
    OwnedImage()=default;
    [[nodiscard]] static std::optional<OwnedImage> create(
        std::shared_ptr<ImageStore> store,std::uint32_t width,std::uint32_t height,std::span<const std::byte> rgba) {
        if(!store) return {};
        const auto id=store->insert(width,height,rgba);
        return id?adopt(std::move(store),*id):std::nullopt;
    }
    [[nodiscard]] static std::optional<OwnedImage> from_encoded(
        std::shared_ptr<ImageStore> store,std::span<const std::byte> encoded) {
        if(!store) return {};
        const auto image=decode_image(encoded);
        return image?create(std::move(store),image->width,image->height,image->rgba):std::nullopt;
    }
    [[nodiscard]] static std::optional<OwnedImage> from_asset(
        std::shared_ptr<ImageStore> store,const AssetPack& pack,std::string_view name) {
        if(!store) return {};
        const auto id=pack.install_image(name,*store);
        return id?adopt(std::move(store),*id):std::nullopt;
    }
    [[nodiscard]] std::uint64_t id() const noexcept { return allocation_?allocation_->id:0; }
    [[nodiscard]] const Image* image() const noexcept {
        return allocation_?allocation_->store->find(allocation_->id):nullptr;
    }
    [[nodiscard]] explicit operator bool() const noexcept { return image()!=nullptr; }
    [[nodiscard]] Size size() const noexcept {
        const auto* pixels=image();
        return pixels?Size{static_cast<float>(pixels->width),static_cast<float>(pixels->height)}:Size{};
    }
    [[nodiscard]] std::shared_ptr<ImageStore> store() const noexcept {
        return allocation_?allocation_->store:std::shared_ptr<ImageStore>{};
    }
    [[nodiscard]] std::shared_ptr<const void> lease() const noexcept { return allocation_; }
private:
    static void release(const std::shared_ptr<ImageStore>& store,std::uint64_t id) noexcept {
        store->unpin(id); (void)store->erase(id);
    }
    struct Allocation {
        std::shared_ptr<ImageStore> store;
        std::uint64_t id{};
        Allocation(std::shared_ptr<ImageStore> store,std::uint64_t id):store(std::move(store)),id(id) {}
        ~Allocation() { OwnedImage::release(store,id); }
    };
    static std::optional<OwnedImage> adopt(std::shared_ptr<ImageStore> store,std::uint64_t id) {
        try {
            if(!store->pin(id)) { (void)store->erase(id); return {}; }
            OwnedImage result;
            result.allocation_=std::make_shared<Allocation>(store,id);
            return result;
        } catch(...) {
            store->unpin(id); (void)store->erase(id); throw;
        }
    }
    std::shared_ptr<Allocation> allocation_;
};

enum class ImageFit { contain,cover,stretch };

[[nodiscard]] inline std::optional<Rect> image_fit_bounds(Size image,Rect bounds,ImageFit fit) noexcept {
    bounds=detail::normalized(bounds);
    if(!std::isfinite(image.width) || !std::isfinite(image.height) || image.width<=0 || image.height<=0) return {};
    if(fit!=ImageFit::contain && fit!=ImageFit::cover && fit!=ImageFit::stretch) return {};
    if(!bounds.width || !bounds.height || fit==ImageFit::stretch) return bounds;
    const double sx=static_cast<double>(bounds.width)/image.width,sy=static_cast<double>(bounds.height)/image.height;
    const double scale=fit==ImageFit::contain?std::min(sx,sy):std::max(sx,sy);
    const double width=image.width*scale,height=image.height*scale;
    const double x=bounds.x+(bounds.width-width)/2,y=bounds.y+(bounds.height-height)/2;
    constexpr double maximum=std::numeric_limits<float>::max();
    if(!std::isfinite(width) || !std::isfinite(height) || width>maximum || height>maximum ||
       !std::isfinite(x) || !std::isfinite(y) || x < -maximum || x>maximum || y < -maximum || y>maximum) return {};
    return Rect{static_cast<float>(x),static_cast<float>(y),static_cast<float>(width),static_cast<float>(height)};
}

class OwnedImageElement : public Styled<OwnedImageElement> {
public:
    OwnedImageElement(std::string key,OwnedImage image,std::string label={})
        :key_(std::move(key)),image_(std::move(image)),label_(std::move(label)) {
        if(key_.empty() || !image_) throw std::invalid_argument("owned image element requires a key and live image");
    }
    OwnedImageElement& fit(ImageFit fit) {
        if(fit!=ImageFit::contain && fit!=ImageFit::cover && fit!=ImageFit::stretch)
            throw std::invalid_argument("unsupported image fit");
        fit_=fit; return *this;
    }
    OwnedImageElement& opacity(float opacity) {
        if(!std::isfinite(opacity)) throw std::invalid_argument("image opacity must be finite");
        opacity_=std::clamp(opacity,0.0f,1.0f); return *this;
    }
    [[nodiscard]] const OwnedImage& image() const noexcept { return image_; }
    [[nodiscard]] Element render() const {
        const auto image=image_; const auto fit=fit_; const auto opacity=opacity_;
        auto element=Element::custom([image](Size available) {
            const auto size=image.size();
            return Size{std::min(size.width,std::max(0.0f,available.width)),
                        std::min(size.height,std::max(0.0f,available.height))};
        },[image,fit,opacity](Scene& scene,Rect bounds) {
            const auto destination=image_fit_bounds(image.size(),bounds,fit);
            if(!destination) return false;
            if(bounds.width<=0 || bounds.height<=0 || opacity==0) return true;
            if(!scene.push_clip(bounds)) return false;
            const bool drawn=scene.image_owned({*destination,image.id(),opacity},image.store(),image.lease());
            const bool popped=scene.pop_clip(); return drawn && popped;
        });
        element.id(key_).style(style_); return element;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t id) const {
        if(!id) throw std::invalid_argument("image accessibility requires a nonzero ID");
        ElementAccessibilityMetadata metadata;
        metadata.id=id; metadata.role=AccessibilityRole::Image; metadata.label=label_;
        return [key=key_,metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            return element.id()==key?std::optional<ElementAccessibilityMetadata>{metadata}:std::nullopt;
        };
    }
private:
    std::string key_;
    OwnedImage image_;
    std::string label_;
    ImageFit fit_{ImageFit::contain};
    float opacity_{1};
};

class ImageView : public Styled<ImageView> {
public:
    ImageView(std::string key,OwnedImage image,std::string label={})
        :key_(std::move(key)),image_(std::move(image)),label_(std::move(label)) {
        (void)OwnedImageElement(key_,image_,label_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const OwnedImage& image() const noexcept { return image_; }
    void set_image(OwnedImage image) {
        if(!image) throw std::invalid_argument("image view requires a live owned image");
        image_=std::move(image);
    }
    void set_fit(ImageFit fit) {
        (void)OwnedImageElement(key_,image_).fit(fit); fit_=fit;
    }
    [[nodiscard]] Element render(Context<ImageView>&) {
        return OwnedImageElement(key_,image_,label_).style(style_).fit(fit_).render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t id) const {
        return OwnedImageElement(key_,image_,label_).accessibility(id);
    }
private:
    std::string key_;
    OwnedImage image_;
    std::string label_;
    ImageFit fit_{ImageFit::contain};
};

} // namespace cx::gpui
