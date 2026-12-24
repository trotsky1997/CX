// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_elf_sections.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using Image = std::vector<std::byte>;

void put(Image& image, std::size_t offset, std::uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i)
        image[offset + i] = std::byte((value >> (8 * i)) & 0xff);
}

// Synthetic ELF64 image with six section headers and tiny opaque payloads.
// Debug payloads exercise section access only; they do not encode DWARF units.
Image fixture() {
    constexpr std::size_t table = 64, count = 6, data = table + count * 64;
    constexpr std::string_view names("\0.shstrtab\0.debug_line\0.debug_str\0.debug_line_str\0.text\0", 57);
    Image image(data + names.size() + 7);
    put(image, 0, 0x464c457f, 4);
    put(image, 4, 2, 1);
    put(image, 5, 1, 1);
    put(image, 6, 1, 1);
    put(image, 16, 1, 2); // ET_REL
    put(image, 20, 1, 4);
    put(image, 40, table, 8);
    put(image, 52, 64, 2);
    put(image, 58, 64, 2);
    put(image, 60, count, 2);
    put(image, 62, 1, 2);
    for (std::size_t i = 0; i < names.size(); ++i)
        image[data + i] = std::byte(static_cast<unsigned char>(names[i]));

    auto header = [&](std::size_t index, std::string_view name, std::uint32_t type,
                      std::size_t offset, std::size_t size, std::uint64_t flags) {
        const auto p = table + index * 64;
        put(image, p, names.find(name), 4);
        put(image, p + 4, type, 4);
        put(image, p + 8, flags, 8);
        put(image, p + 24, offset, 8);
        put(image, p + 32, size, 8);
    };
    header(1, ".shstrtab", 3, data, names.size(), 0);
    const auto payload = data + names.size();
    header(2, ".debug_line", 1, payload, 2, 0);
    header(3, ".debug_str", 1, payload + 2, 2, 0);
    header(4, ".debug_line_str", 1, payload + 4, 2, 0);
    header(5, ".text", 1, payload + 6, 1, 6);
    image[payload] = std::byte{0x11};
    image[payload + 2] = std::byte{'a'};
    image[payload + 4] = std::byte{'b'};
    return image;
}

} // namespace

int main() {
    using namespace cx::debug;
    auto image = fixture();
    ElfError error;
    auto sections = ElfSections::parse(image, error);
    assert(sections && !error.message);
    assert(sections->debug_line()->bytes.size() == 2);
    assert(sections->debug_line()->bytes[0] == std::byte{0x11});
    assert(sections->debug_str()->bytes[0] == std::byte{'a'});
    assert(sections->debug_line_str()->bytes[0] == std::byte{'b'});
    assert(sections->text()->size == 1 && sections->text()->flags == 6);

    auto bad = image;
    put(bad, 4, 1, 1);
    assert(!ElfSections::parse(bad, error) && error.offset == 4);
    bad = image;
    put(bad, 5, 2, 1);
    assert(!ElfSections::parse(bad, error) && error.offset == 5);
    bad = image;
    put(bad, 64 + 2 * 64 + 8, 0x800, 8);
    assert(!ElfSections::parse(bad, error) && error.offset == 200);
    bad = image;
    put(bad, 40, UINT64_MAX, 8);
    assert(!ElfSections::parse(bad, error) && error.offset == 40);
    bad = image;
    put(bad, 62, 0xffff, 2);
    assert(!ElfSections::parse(bad, error) && error.offset == 62);
    bad = image;
    put(bad, 64 + 2 * 64 + 32, UINT64_MAX, 8);
    assert(!ElfSections::parse(bad, error) && error.offset == 216);
    bad = image;
    put(bad, 64 + 3 * 64, 11, 4); // Duplicate .debug_line name.
    assert(!ElfSections::parse(bad, error) && error.offset == 256);
    assert(!ElfSections::parse(std::span<const std::byte>(image).first(20), error));
}
