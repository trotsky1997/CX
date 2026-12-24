// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "slider.hpp"
#include "view_context.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>

namespace cx::gpui {

// A View model that owns its RGBA value and renders four keyboard and pointer
// accessible sliders, a live swatch, and optionally an owned hexadecimal label.
// Keep this object in a View so its channel state survives Element tree rebuilds.
class ColorPickerElement {
public:
    using ChangeCallback = std::function<void(const Color&)>;

    explicit ColorPickerElement(Color initial = {}, std::string id = "color-picker",
                                bool show_hex = true, ChangeCallback on_change = {})
        : color_(initial), id_(std::move(id)), show_hex_(show_hex),
          on_change_(std::move(on_change)),
          red_(channel_range(), initial.r), green_(channel_range(), initial.g),
          blue_(channel_range(), initial.b), alpha_(channel_range(), initial.a) {
        if (id_.empty()) throw std::invalid_argument("color picker id cannot be empty");
    }

    [[nodiscard]] Color color() const noexcept { return color_; }
    [[nodiscard]] const std::string& id() const noexcept { return id_; }
    [[nodiscard]] bool show_hex() const noexcept { return show_hex_; }
    void show_hex(bool value) noexcept { show_hex_ = value; }
    void set_on_change(ChangeCallback callback) { on_change_ = std::move(callback); }

    bool set_color(Color value) {
        if (value.r == color_.r && value.g == color_.g && value.b == color_.b && value.a == color_.a)
            return false;
        color_ = value;
        red_.set_value(value.r);
        green_.set_value(value.g);
        blue_.set_value(value.b);
        alpha_.set_value(value.a);
        if (on_change_) on_change_(color_);
        return true;
    }

    [[nodiscard]] Element render(Context<ColorPickerElement>& context) {
        const auto paint_color = color_;
        auto swatch = Element::custom(
            [](Size available) { return Size{available.width, 28.0f}; },
            [paint_color](Scene& scene, Rect bounds) {
                return scene.rect(DrawRect{bounds, paint_color, 4.0f});
            });
        swatch.id(id_ + ".swatch").focusable(false);

        auto root = div();
        root.id(id_).flex_col().gap(6.0f).w_full();
        root.child(std::move(swatch));
        root.child(channel("Red", "red", red_, context));
        root.child(channel("Green", "green", green_, context));
        root.child(channel("Blue", "blue", blue_, context));
        root.child(channel("Alpha", "alpha", alpha_, context));
        if (show_hex_) root.child(text(hex_label()).id(id_ + ".hex"));
        return root;
    }

    [[nodiscard]] std::string hex_label() const {
        constexpr char digits[] = "0123456789ABCDEF";
        std::string value = "#00000000";
        const std::uint8_t channels[] = {color_.r, color_.g, color_.b, color_.a};
        for (std::size_t i = 0; i < 4; ++i) {
            value[1 + i * 2] = digits[channels[i] >> 4];
            value[2 + i * 2] = digits[channels[i] & 0x0f];
        }
        return value;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-14)
            throw std::invalid_argument("color picker accessibility IDs require available space");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label) {
            ElementAccessibilityMetadata info;
            info.id=id; info.role=role; info.label=std::move(label);
            metadata.emplace(std::move(key),std::move(info));
        };
        add(id_,base,AccessibilityRole::Group,"RGBA color");
        add(id_+".swatch",base+1,AccessibilityRole::Image,hex_label());
        add(id_+".hex",base+2,AccessibilityRole::Label,hex_label());
        const Slider* sliders[]={&red_,&green_,&blue_,&alpha_};
        const char* names[]={"red","green","blue","alpha"};
        const char* labels[]={"Red","Green","Blue","Alpha"};
        for(std::size_t i=0;i<4;++i) {
            const auto key=id_+"."+names[i];
            add(key+".row",base+3+i*3,AccessibilityRole::Group,labels[i]);
            add(key+".label",base+4+i*3,AccessibilityRole::Label,labels[i]);
            metadata.emplace(key,sliders[i]->accessibility(base+5+i*3,labels[i]));
        }
        return [metadata=std::move(metadata),fallback=std::move(fallback)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            if(found!=metadata.end()) return found->second;
            return fallback?fallback(element):std::nullopt;
        };
    }

private:
    static SliderRange channel_range() { return {0.0, 255.0, 1.0}; }

    Element channel(const char* label, const char* name, Slider& slider,
                    Context<ColorPickerElement>& context) {
        auto row = div();
        row.id(id_ + "." + name + ".row").flex_row().items_center().gap(8.0f).w_full();
        row.child(text(label).id(id_ + "." + name + ".label").w(48.0f));
        row.child(slider.render(context, id_ + "." + name,
            [name = std::string(name)](ColorPickerElement& model, double value) {
                Color next = model.color_;
                const auto channel_value = static_cast<std::uint8_t>(value);
                if (name == "red") next.r = channel_value;
                else if (name == "green") next.g = channel_value;
                else if (name == "blue") next.b = channel_value;
                else next.a = channel_value;
                // Slider already changed its retained value. Synchronize the
                // color and notify the consumer exactly once for this change.
                if (next.r != model.color_.r || next.g != model.color_.g ||
                    next.b != model.color_.b || next.a != model.color_.a) {
                    model.color_ = next;
                    if (model.on_change_) model.on_change_(model.color_);
                }
            }));
        return row;
    }

    Color color_{};
    std::string id_;
    bool show_hex_{true};
    ChangeCallback on_change_;
    Slider red_, green_, blue_, alpha_;
};

} // namespace cx::gpui
