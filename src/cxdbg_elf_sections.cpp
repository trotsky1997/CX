// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_elf_sections.hpp"

#include <string_view>

namespace cx::debug {
namespace {

using Bytes = std::span<const std::byte>;

bool contains(Bytes bytes, std::uint64_t offset, std::uint64_t size) {
    return offset <= bytes.size() && size <= bytes.size() - offset;
}

// Called only after the containing range has been checked.
std::uint64_t read_le(Bytes bytes, std::size_t offset, unsigned width) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::uint64_t(std::to_integer<unsigned char>(bytes[offset + i])) << (8 * i);
    return value;
}

struct Header {
    std::uint32_t name;
    std::uint32_t type;
    std::uint64_t flags, address, offset, size;
};

Header section_header(Bytes image, std::size_t pos) {
    return {static_cast<std::uint32_t>(read_le(image, pos, 4)),
            static_cast<std::uint32_t>(read_le(image, pos + 4, 4)),
            read_le(image, pos + 8, 8), read_le(image, pos + 16, 8),
            read_le(image, pos + 24, 8), read_le(image, pos + 32, 8)};
}

} // namespace

std::optional<ElfSections> ElfSections::parse(Bytes image, ElfError& error) {
    error = {};
    auto fail = [&](std::uint64_t offset, const char* message) -> std::optional<ElfSections> {
        error = {offset, message};
        return std::nullopt;
    };
    if (!contains(image, 0, 16)) return fail(0, "truncated ELF identification");
    if (read_le(image, 0, 4) != 0x464c457f) return fail(0, "invalid ELF magic");
    if (read_le(image, 4, 1) == 1) return fail(4, "ELF32 is unsupported");
    if (read_le(image, 4, 1) != 2) return fail(4, "unsupported ELF class");
    if (read_le(image, 5, 1) == 2) return fail(5, "big-endian ELF is unsupported");
    if (read_le(image, 5, 1) != 1) return fail(5, "unsupported ELF byte order");
    if (read_le(image, 6, 1) != 1) return fail(6, "unsupported ELF identification version");
    if (!contains(image, 0, 64)) return fail(16, "truncated ELF64 header");
    if (read_le(image, 20, 4) != 1) return fail(20, "unsupported ELF version");
    if (read_le(image, 52, 2) != 64) return fail(52, "invalid ELF64 header size");

    const auto table = read_le(image, 40, 8);
    const auto stride = read_le(image, 58, 2);
    const auto count = read_le(image, 60, 2);
    const auto names_index = read_le(image, 62, 2);
    if (!table) return fail(40, "section table missing");
    if (stride != 64) return fail(58, "invalid ELF64 section header size");
    if (!count || count >= 0xff00) return fail(60, "extended section numbering is unsupported");
    if (count > 16384) return fail(60, "section count exceeds limit");
    if (names_index == 0xffff) return fail(62, "extended string table index is unsupported");
    if (!names_index || names_index >= count) return fail(62, "invalid section name table index");
    if (!contains(image, table, count * stride)) return fail(40, "section table outside image");

    auto position = [&](std::uint64_t index) {
        return static_cast<std::size_t>(table + index * stride);
    };
    if (section_header(image, position(0)).type != 0)
        return fail(position(0) + 4, "invalid null section");
    const auto names = section_header(image, position(names_index));
    if (names.type != 3) return fail(position(names_index) + 4, "section names are not a string table");
    if (names.flags & 0x800) return fail(position(names_index) + 8, "compressed section names are unsupported");
    if (!contains(image, names.offset, names.size) || !names.size)
        return fail(position(names_index) + 24, "invalid section name table range");
    const auto strings = image.subspan(static_cast<std::size_t>(names.offset),
                                       static_cast<std::size_t>(names.size));
    if (strings.front() != std::byte{0} || strings.back() != std::byte{0})
        return fail(names.offset, "invalid section name table delimiters");

    ElfSections result;
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto pos = position(i);
        const auto h = section_header(image, pos);
        if (h.name >= strings.size()) return fail(pos, "section name outside string table");
        std::size_t length = 0;
        while (length < 4096 && length < strings.size() - h.name &&
               strings[h.name + length] != std::byte{0}) ++length;
        if (length == 4096 || length == strings.size() - h.name)
            return fail(names.offset + h.name, "unterminated or oversized section name");
        const std::string_view name(reinterpret_cast<const char*>(strings.data() + h.name), length);

        // SHT_NULL and SHT_NOBITS have no file-backed payload.
        if (h.type != 0 && h.type != 8 && !contains(image, h.offset, h.size))
            return fail(pos + 24, "section payload outside image");
        if (name == ".zdebug_line" || name == ".zdebug_str" || name == ".zdebug_line_str" ||
            name == ".zdebug_info" || name == ".zdebug_abbrev")
            return fail(pos, "GNU compressed debug sections are unsupported");
        std::optional<ElfSection>* target = nullptr;
        if (name == ".debug_line") target = &result.line_;
        else if (name == ".debug_info") target=&result.info_;
        else if (name == ".debug_str") target = &result.str_;
        else if (name == ".debug_line_str") target = &result.line_str_;
        else if (name == ".text") target = &result.text_;
        else if (name == ".debug_ranges") target = &result.ranges_;
        else if (name == ".debug_rnglists") target = &result.rnglists_;
        else if (name == ".debug_abbrev") target=&result.abbrev_;
        else if (name == ".debug_str_offsets") target=&result.str_offsets_;
        else if (name == ".debug_addr") target=&result.addr_;
        if (!target) continue;
        if (*target) return fail(pos, "duplicate requested section");
        if (h.flags & 0x800) return fail(pos + 8, "compressed sections are unsupported");
        if (h.type != 1) return fail(pos + 4, "requested section must be file-backed PROGBITS");
        *target = ElfSection{h.offset, h.address, h.size, h.flags,
            image.subspan(static_cast<std::size_t>(h.offset), static_cast<std::size_t>(h.size))};
    }
    return result;
}

} // namespace cx::debug
