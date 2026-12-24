#include "cx/gpui/asset_pack.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <string_view>
#include <vector>

int main() {
    using cx::gpui::AssetPack;
    constexpr std::array<std::byte, 14> ppm{
        std::byte{'P'}, std::byte{'6'}, std::byte{' '}, std::byte{'1'}, std::byte{' '},
        std::byte{'1'}, std::byte{' '}, std::byte{'2'}, std::byte{'5'}, std::byte{'5'},
        std::byte{'\n'}, std::byte{0x12}, std::byte{0x34}, std::byte{0x56}};
    constexpr std::string_view shader = "#version 330 core\nvoid main() {}\n";

    AssetPack pack(128, 2);
    assert(pack.add_image("pixel.ppm", ppm));
    assert(pack.add_text("shader.glsl", shader));
    assert(!pack.add_text("shader.glsl", "duplicate"));
    assert(!pack.add_text("bad name", "invalid"));
    assert(!pack.add_text("third", "limit"));

    const auto encoded = pack.write();
    auto decoded = AssetPack::read(encoded, 128, 2);
    assert(decoded && decoded->size() == 2);
    assert(decoded->text("shader.glsl") == shader);
    assert(!decoded->text("pixel.ppm"));
    const auto stored = decoded->bytes("pixel.ppm");
    assert(stored && stored->size() == ppm.size());
    assert(std::equal(stored->begin(), stored->end(), ppm.begin()));

    cx::gpui::ImageStore images;
    const auto id = decoded->install_image("pixel.ppm", images);
    assert(id && images.find(*id) && images.find(*id)->width == 1);
    assert(!decoded->install_image("shader.glsl", images));

    assert(!AssetPack::read(std::span<const std::byte>(encoded).first(encoded.size() - 1)));
    assert(!AssetPack::read(encoded, 8, 2));
    assert(!AssetPack::read(encoded, 128, 1));
    auto trailing = encoded;
    trailing.push_back(std::byte{0});
    assert(!AssetPack::read(trailing));

    AssetPack tiny(2, 3);
    assert(!tiny.add_text("too-large", "abc"));
    assert(!tiny.add_text("", "x"));
    assert(!tiny.add_text("binary", std::array{std::byte{'a'}, std::byte{0}}));
}
