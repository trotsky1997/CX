#include "asset_pack.hpp"

#include "image_decode.hpp"

#include <algorithm>
#include <limits>
#include <string>

namespace cx::gpui {
namespace {

constexpr std::size_t header_size = 10;
constexpr std::size_t record_header_size = 10;

bool valid_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 255) return false;
    for (unsigned char c : name)
        if (c < 0x21 || c > 0x7e) return false;
    return true;
}

std::uint16_t read_u16(std::span<const std::byte> data, std::size_t at) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<unsigned>(data[at]) |
        (std::to_integer<unsigned>(data[at + 1]) << 8));
}

std::uint64_t read_u64(std::span<const std::byte> data, std::size_t at) noexcept {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<std::uint64_t>(std::to_integer<unsigned>(data[at + i])) << (i * 8);
    return value;
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xff));
    out.push_back(static_cast<std::byte>((value >> 8) & 0xff));
}

void append_u64(std::vector<std::byte>& out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        out.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xff));
}

} // namespace

AssetPack::AssetPack(std::size_t byte_budget, std::size_t count_limit) noexcept
    : byte_budget_(byte_budget), count_limit_(count_limit) {}

bool AssetPack::add_image(std::string_view name, std::span<const std::byte> encoded) {
    if (!valid_name(name) || entries_.size() >= count_limit_ ||
        payload_bytes_ > byte_budget_ || encoded.size() > byte_budget_ - payload_bytes_ ||
        contains(name)) return false;
    OwnedEntry entry{std::string(name), AssetKind::image,
                     std::vector<std::byte>(encoded.begin(), encoded.end())};
    entries_.push_back(std::move(entry));
    payload_bytes_ += encoded.size();
    return true;
}

bool AssetPack::add_text(std::string_view name, std::span<const std::byte> data) {
    if (!valid_name(name) || entries_.size() >= count_limit_ ||
        payload_bytes_ > byte_budget_ || data.size() > byte_budget_ - payload_bytes_ ||
        contains(name) || std::find(data.begin(), data.end(), std::byte{0}) != data.end())
        return false;
    OwnedEntry entry{std::string(name), AssetKind::text,
                     std::vector<std::byte>(data.begin(), data.end())};
    entries_.push_back(std::move(entry));
    payload_bytes_ += data.size();
    return true;
}

bool AssetPack::add_text(std::string_view name, std::string_view data) {
    return add_text(name, std::as_bytes(std::span(data.data(), data.size())));
}

std::vector<std::byte> AssetPack::write() const {
    std::vector<std::byte> out;
    out.reserve(header_size + entries_.size() * record_header_size + payload_bytes_);
    out.insert(out.end(), {std::byte{'C'}, std::byte{'X'}, std::byte{'A'}, std::byte{'P'}});
    append_u16(out, 1);
    const auto count = static_cast<std::uint32_t>(entries_.size());
    for (unsigned i = 0; i < 4; ++i)
        out.push_back(static_cast<std::byte>((count >> (i * 8)) & 0xff));
    for (const auto& entry : entries_) {
        out.push_back(static_cast<std::byte>(entry.kind));
        out.push_back(static_cast<std::byte>(entry.name.size()));
        append_u64(out, static_cast<std::uint64_t>(entry.payload.size()));
        for (unsigned char c : entry.name) out.push_back(static_cast<std::byte>(c));
        out.insert(out.end(), entry.payload.begin(), entry.payload.end());
    }
    return out;
}

std::optional<AssetPack> AssetPack::read(std::span<const std::byte> data,
                                         std::size_t byte_budget,
                                         std::size_t count_limit) {
    if (data.size() < header_size || data[0] != std::byte{'C'} ||
        data[1] != std::byte{'X'} || data[2] != std::byte{'A'} ||
        data[3] != std::byte{'P'} || read_u16(data, 4) != 1) return std::nullopt;
    std::uint32_t count = 0;
    for (unsigned i = 0; i < 4; ++i)
        count |= std::to_integer<std::uint32_t>(data[6 + i]) << (i * 8);
    if (count > count_limit) return std::nullopt;

    AssetPack result(byte_budget, count_limit);
    std::size_t at = header_size;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (data.size() - at < record_header_size) return std::nullopt;
        const auto raw_kind = std::to_integer<unsigned>(data[at]);
        const auto name_size = std::to_integer<std::size_t>(data[at + 1]);
        const auto payload_size64 = read_u64(data, at + 2);
        at += record_header_size;
        if ((raw_kind != static_cast<unsigned>(AssetKind::image) &&
             raw_kind != static_cast<unsigned>(AssetKind::text)) ||
            payload_size64 > std::numeric_limits<std::size_t>::max() ||
            name_size > data.size() - at) return std::nullopt;
        const auto payload_size = static_cast<std::size_t>(payload_size64);
        std::string name;
        name.reserve(name_size);
        for (std::size_t n = 0; n < name_size; ++n)
            name.push_back(static_cast<char>(std::to_integer<unsigned char>(data[at + n])));
        at += name_size;
        if (payload_size > data.size() - at) return std::nullopt;
        const auto payload = data.subspan(at, payload_size);
        at += payload_size;
        const bool accepted = raw_kind == static_cast<unsigned>(AssetKind::image)
            ? result.add_image(name, payload) : result.add_text(name, payload);
        if (!accepted) return std::nullopt;
    }
    if (at != data.size()) return std::nullopt;
    return result;
}

std::size_t AssetPack::size() const noexcept { return entries_.size(); }
std::size_t AssetPack::payload_bytes() const noexcept { return payload_bytes_; }

bool AssetPack::contains(std::string_view name) const noexcept {
    return std::any_of(entries_.begin(), entries_.end(),
                       [name](const auto& entry) { return entry.name == name; });
}

std::optional<AssetKind> AssetPack::kind(std::string_view name) const noexcept {
    for (const auto& entry : entries_)
        if (entry.name == name) return entry.kind;
    return std::nullopt;
}

std::optional<std::span<const std::byte>> AssetPack::bytes(std::string_view name) const noexcept {
    for (const auto& entry : entries_)
        if (entry.name == name) return std::span<const std::byte>(entry.payload);
    return std::nullopt;
}

std::optional<std::uint64_t> AssetPack::install_image(std::string_view name,
                                                       ImageStore& store) const {
    const auto asset = bytes(name);
    if (!asset || kind(name) != AssetKind::image) return std::nullopt;
    auto decoded = decode_image(*asset);
    if (!decoded) return std::nullopt;
    return store.insert(decoded->width, decoded->height, decoded->rgba);
}

std::optional<std::string_view> AssetPack::text(std::string_view name) const noexcept {
    const auto asset_kind = kind(name);
    const auto asset = bytes(name);
    if (!asset || asset_kind != AssetKind::text ||
        std::find(asset->begin(), asset->end(), std::byte{0}) != asset->end()) return std::nullopt;
    return std::string_view(reinterpret_cast<const char*>(asset->data()), asset->size());
}

} // namespace cx::gpui
