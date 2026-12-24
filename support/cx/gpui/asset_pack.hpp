#pragma once

#include "image.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

enum class AssetKind : std::uint8_t {
    image = 1,
    text = 2
};

// Deterministic CXAP v1 pack. Names are nonempty printable ASCII (0x21..0x7e),
// unique, and at most 255 bytes. Text assets are byte strings without NUL.
class AssetPack {
public:
    static constexpr std::size_t default_byte_budget = 64u * 1024u * 1024u;
    static constexpr std::size_t default_count_limit = 4096;

    explicit AssetPack(std::size_t byte_budget = default_byte_budget,
                       std::size_t count_limit = default_count_limit) noexcept;

    [[nodiscard]] bool add_image(std::string_view name, std::span<const std::byte> encoded);
    [[nodiscard]] bool add_text(std::string_view name, std::span<const std::byte> text);
    [[nodiscard]] bool add_text(std::string_view name, std::string_view text);

    // Encoding is little-endian: magic CXAP, version u16, count u32, followed
    // by count records {kind u8, name length u8, payload length u64, name,
    // payload}. Records preserve insertion order; no padding or trailing bytes.
    [[nodiscard]] std::vector<std::byte> write() const;
    [[nodiscard]] static std::optional<AssetPack> read(
        std::span<const std::byte> encoded,
        std::size_t byte_budget = default_byte_budget,
        std::size_t count_limit = default_count_limit);

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t payload_bytes() const noexcept;
    [[nodiscard]] bool contains(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<AssetKind> kind(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<std::span<const std::byte>> bytes(
        std::string_view name) const noexcept;

    // Returns nullopt for a missing/non-image asset or a decode/store failure.
    [[nodiscard]] std::optional<std::uint64_t> install_image(
        std::string_view name, ImageStore& store) const;

    // Returns nullopt for a missing/non-text asset or text containing NUL.
    [[nodiscard]] std::optional<std::string_view> text(
        std::string_view name) const noexcept;

private:
    struct OwnedEntry {
        std::string name;
        AssetKind kind;
        std::vector<std::byte> payload;
    };

    std::size_t byte_budget_;
    std::size_t count_limit_;
    std::size_t payload_bytes_ = 0;
    std::vector<OwnedEntry> entries_;
};

} // namespace cx::gpui
