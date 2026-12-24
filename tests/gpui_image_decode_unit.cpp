#include "cx/gpui/image_decode.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

void append_u16(std::vector<std::byte> &out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xff));
    out.push_back(static_cast<std::byte>((value >> 8) & 0xff));
}

void append_u32(std::vector<std::byte> &out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<std::byte>((value >> shift) & 0xff));
}

std::vector<std::byte> make_bmp_2x2() {
    // 24-bit BI_RGB, bottom-up, 2 pixels per row plus 2 padding bytes.
    std::vector<std::byte> b{'B'_b};
    return b;
}

} // namespace

int main() {
    constexpr std::array<std::byte, 17> ppm{
        std::byte{'P'}, std::byte{'6'}, std::byte{' '}, std::byte{'1'}, std::byte{' '},
        std::byte{'1'}, std::byte{' '}, std::byte{'2'}, std::byte{'5'}, std::byte{'5'},
        std::byte{'\n'}, std::byte{0x12}, std::byte{0x34}, std::byte{0x56}, std::byte{0}, std::byte{0}, std::byte{0}};
    const auto decoded = cx::gpui::decode_image(ppm);
    assert(decoded && decoded->width == 1 && decoded->height == 1);
    assert(decoded->rgba.size() == 4 && decoded->rgba[0] == std::byte{0x12} &&
           decoded->rgba[1] == std::byte{0x34} && decoded->rgba[2] == std::byte{0x56} &&
           decoded->rgba[3] == std::byte{255});
    assert(!cx::gpui::decode_image(ppm, 3));
    assert(!cx::gpui::decode_image(std::span<const std::byte>{}));
}
