#include "image_decode.hpp"

#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

namespace cx::gpui {
namespace {

constexpr std::uint32_t max_dimension = 16384;

[[nodiscard]] std::uint8_t byte_at(std::span<const std::byte> data,
                                   std::size_t offset) noexcept {
    return std::to_integer<std::uint8_t>(data[offset]);
}

[[nodiscard]] std::uint16_t le16(std::span<const std::byte> data,
                                 std::size_t offset) noexcept {
    return static_cast<std::uint16_t>(byte_at(data, offset)) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(byte_at(data, offset + 1)) << 8);
}

[[nodiscard]] std::uint32_t le32(std::span<const std::byte> data,
                                 std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(byte_at(data, offset)) |
           (static_cast<std::uint32_t>(byte_at(data, offset + 1)) << 8) |
           (static_cast<std::uint32_t>(byte_at(data, offset + 2)) << 16) |
           (static_cast<std::uint32_t>(byte_at(data, offset + 3)) << 24);
}

[[nodiscard]] bool output_size(std::uint32_t width, std::uint32_t height,
                               std::size_t limit, std::size_t &size) noexcept {
    if (width == 0 || height == 0 || width > max_dimension || height > max_dimension)
        return false;
    constexpr auto max = std::numeric_limits<std::size_t>::max();
    const auto w = static_cast<std::size_t>(width);
    const auto h = static_cast<std::size_t>(height);
    if (w > max / h || w * h > max / 4)
        return false;
    size = w * h * 4;
    return size <= limit;
}

struct PpmParser {
    std::span<const std::byte> data;
    std::size_t pos = 0;

    void skip_space_and_comments() noexcept {
        for (;;) {
            while (pos < data.size()) {
                const auto c = byte_at(data, pos);
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\f' && c != '\v')
                    break;
                ++pos;
            }
            if (pos == data.size() || byte_at(data, pos) != '#')
                return;
            while (pos < data.size() && byte_at(data, pos) != '\n' && byte_at(data, pos) != '\r')
                ++pos;
        }
    }

    [[nodiscard]] bool number(std::uint32_t &value) noexcept {
        skip_space_and_comments();
        if (pos == data.size() || byte_at(data, pos) < '0' || byte_at(data, pos) > '9')
            return false;
        std::uint32_t n = 0;
        do {
            const auto digit = static_cast<std::uint32_t>(byte_at(data, pos) - '0');
            if (n > (std::numeric_limits<std::uint32_t>::max() - digit) / 10)
                return false;
            n = n * 10 + digit;
            ++pos;
        } while (pos < data.size() && byte_at(data, pos) >= '0' && byte_at(data, pos) <= '9');
        value = n;
        return true;
    }
};

[[nodiscard]] std::optional<Image> decode_ppm(std::span<const std::byte> data,
                                               std::size_t limit) {
    PpmParser parser{data};
    if (data.size() < 2 || byte_at(data, 0) != 'P' || byte_at(data, 1) != '6')
        return std::nullopt;
    parser.pos = 2;
    std::uint32_t width = 0, height = 0, maxval = 0;
    if (!parser.number(width) || !parser.number(height) || !parser.number(maxval) || maxval != 255)
        return std::nullopt;
    // The P6 raster begins after one required whitespace separator. CRLF is one separator.
    if (parser.pos >= data.size())
        return std::nullopt;
    const auto separator = byte_at(data, parser.pos++);
    if (separator != ' ' && separator != '\t' && separator != '\r' && separator != '\n' &&
        separator != '\f' && separator != '\v')
        return std::nullopt;
    if (separator == '\r' && parser.pos < data.size() && byte_at(data, parser.pos) == '\n')
        ++parser.pos;

    std::size_t rgba_size = 0;
    if (!output_size(width, height, limit, rgba_size))
        return std::nullopt;
    const auto pixels = static_cast<std::size_t>(width) * height;
    if (pixels > (data.size() - parser.pos) / 3 || data.size() - parser.pos != pixels * 3)
        return std::nullopt;

    Image image{width, height, std::vector<std::byte>(rgba_size)};
    for (std::size_t i = 0; i < pixels; ++i) {
        image.rgba[4 * i] = data[parser.pos + 3 * i];
        image.rgba[4 * i + 1] = data[parser.pos + 3 * i + 1];
        image.rgba[4 * i + 2] = data[parser.pos + 3 * i + 2];
        image.rgba[4 * i + 3] = std::byte{255};
    }
    return image;
}

[[nodiscard]] std::optional<Image> decode_bmp(std::span<const std::byte> data,
                                               std::size_t limit) {
    if (data.size() < 54 || byte_at(data, 0) != 'B' || byte_at(data, 1) != 'M')
        return std::nullopt;
    const auto pixel_offset = static_cast<std::size_t>(le32(data, 10));
    const auto dib_size = le32(data, 14);
    if (dib_size < 40 || static_cast<std::size_t>(dib_size) > data.size() - 14)
        return std::nullopt;
    const auto signed_width = static_cast<std::int32_t>(le32(data, 18));
    const auto signed_height = static_cast<std::int32_t>(le32(data, 22));
    if (signed_width <= 0 || signed_height == 0 || signed_height == std::numeric_limits<std::int32_t>::min() ||
        le16(data, 26) != 1 || le32(data, 30) != 0)
        return std::nullopt;
    const auto bits = le16(data, 28);
    if (bits != 24 && bits != 32)
        return std::nullopt;
    const auto width = static_cast<std::uint32_t>(signed_width);
    const auto height = static_cast<std::uint32_t>(signed_height < 0 ? -signed_height : signed_height);
    std::size_t rgba_size = 0;
    if (!output_size(width, height, limit, rgba_size))
        return std::nullopt;

    const std::size_t bytes_per_pixel = bits / 8;
    const std::size_t w = width, h = height;
    if (w > (std::numeric_limits<std::size_t>::max() - 3) / bytes_per_pixel)
        return std::nullopt;
    const std::size_t raw_row = w * bytes_per_pixel;
    const std::size_t row_stride = (raw_row + 3) & ~std::size_t{3};
    if (h > std::numeric_limits<std::size_t>::max() / row_stride)
        return std::nullopt;
    const std::size_t raster_size = h * row_stride;
    if (pixel_offset > data.size() || raster_size > data.size() - pixel_offset)
        return std::nullopt;

    Image image{width, height, std::vector<std::byte>(rgba_size)};
    const bool top_down = signed_height < 0;
    for (std::size_t y = 0; y < h; ++y) {
        const std::size_t source_y = top_down ? y : h - 1 - y;
        const std::size_t source_row = pixel_offset + source_y * row_stride;
        for (std::size_t x = 0; x < w; ++x) {
            const std::size_t src = source_row + x * bytes_per_pixel;
            const std::size_t dst = (y * w + x) * 4;
            image.rgba[dst] = data[src + 2];
            image.rgba[dst + 1] = data[src + 1];
            image.rgba[dst + 2] = data[src];
            image.rgba[dst + 3] = bits == 32 ? data[src + 3] : std::byte{255};
        }
    }
    return image;
}

} // namespace

std::optional<Image> decode_image(std::span<const std::byte> encoded,
                                  std::size_t max_output_bytes) {
    if (encoded.size() >= 2 && byte_at(encoded, 0) == 'P' && byte_at(encoded, 1) == '6')
        return decode_ppm(encoded, max_output_bytes);
    if (encoded.size() >= 2 && byte_at(encoded, 0) == 'B' && byte_at(encoded, 1) == 'M')
        return decode_bmp(encoded, max_output_bytes);
    return std::nullopt;
}

} // namespace cx::gpui
