// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pe_section_address.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <string>

namespace {

void put16(std::string& b, std::size_t p, std::uint16_t v) {
    b.at(p) = static_cast<char>(v & 0xff);
    b.at(p + 1) = static_cast<char>((v >> 8) & 0xff);
}

void put32(std::string& b, std::size_t p, std::uint32_t v) {
    put16(b, p, static_cast<std::uint16_t>(v));
    put16(b, p + 2, static_cast<std::uint16_t>(v >> 16));
}

void put64(std::string& b, std::size_t p, std::uint64_t v) {
    put32(b, p, static_cast<std::uint32_t>(v));
    put32(b, p + 4, static_cast<std::uint32_t>(v >> 32));
}

constexpr std::size_t pe = 0x80;
constexpr std::size_t opt = pe + 24;

std::string make_image(bool wide) {
    std::string b(0x600, '\0');
    put16(b, 0, 0x5a4d);
    put32(b, 0x3c, static_cast<std::uint32_t>(pe));
    put32(b, pe, 0x4550);
    put16(b, pe + 4, wide ? 0x8664 : 0x014c);
    put16(b, pe + 6, 2);
    const std::uint16_t optional_size = wide ? 0xf0 : 0xe0;
    put16(b, pe + 20, optional_size);
    put16(b, opt, wide ? 0x20b : 0x10b);
    if (wide) put64(b, opt + 24, 0x140000000ULL);
    else put32(b, opt + 28, 0x400000);
    const std::size_t s = opt + optional_size;
    b.replace(s, 5, ".text");
    put32(b, s + 8, 0x300);
    put32(b, s + 12, 0x1000);
    put32(b, s + 16, 0x200);
    put32(b, s + 20, 0x400);
    b.replace(s + 40, 5, ".data");
    put32(b, s + 48, 0x80);
    put32(b, s + 52, 0x2000);
    put32(b, s + 56, 0x100);
    put32(b, s + 60, 0x500);
    return b;
}

void test_mapping() {
    using namespace cx::debug;
    auto b = make_image(false);
    auto table = parse_pe_address_sections(b);
    assert(table && table.table->sections.size() == 2);
    assert(table.table->sections[0].name == ".text");
    auto a = map_codeview_section_address(b, 1, 0x1ff);
    assert(a && a.address->architecture == PeArchitecture::x86);
    assert(a.address->rva == 0x11ff);
    assert(a.address->preferred_va == 0x4011ff);
    assert(a.address->file_offset == 0x5ff);
    a = map_codeview_section_address(b, 1, 0x200);
    assert(a && a.address->rva == 0x1200 && !a.address->file_offset);
    a = map_codeview_section_address(b, 1, 0x2ff);
    assert(a && !a.address->file_offset);
    assert(map_codeview_section_address(b, 1, 0x300).error ==
           PeSectionAddressError::offset_out_of_range);
    a = map_codeview_section_address(b, 2, 0xff);
    assert(a && a.address->rva == 0x20ff && a.address->file_offset == 0x5ff);
    assert(map_codeview_section_address(b, 2, 0x100).error ==
           PeSectionAddressError::offset_out_of_range);
    assert(map_codeview_section_address(b, 0, 0).error == PeSectionAddressError::invalid_section);
    assert(map_codeview_section_address(b, 3, 0).error == PeSectionAddressError::invalid_section);

    b = make_image(true);
    a = map_codeview_section_address(b, 1, 0);
    assert(a && a.address->architecture == PeArchitecture::x64);
    assert(a.address->preferred_va == 0x140001000ULL);
    assert(a.address->file_offset == 0x400);
    put16(b, pe + 4, 0xaa64);
    a = map_codeview_section_address(b, 1, 0);
    assert(a && a.address->architecture == PeArchitecture::arm64);
    b = make_image(false);
    put16(b, pe + 4, 0x01c4);
    a = map_codeview_section_address(b, 1, 0);
    assert(a && a.address->architecture == PeArchitecture::arm);
}

void test_malformed_and_bounds() {
    using namespace cx::debug;
    auto b = make_image(false);
    assert(parse_pe_address_sections({}).error == PeSectionAddressError::truncated);
    assert(parse_pe_address_sections(std::string_view(b.data(), 0x90)).error ==
           PeSectionAddressError::truncated);
    assert(parse_pe_address_sections(std::string_view(b.data(), 0x1c0)).error ==
           PeSectionAddressError::truncated);
    assert(parse_pe_address_sections(std::string_view(b.data(), 0x5ff)).error ==
           PeSectionAddressError::truncated);
    put16(b, 0, 0);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
    b = make_image(false);
    put32(b, pe, 0);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
    b = make_image(false);
    put32(b, 0x3c, 0xffffffff);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
    b = make_image(false);
    put16(b, pe + 4, 0xffff);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::unsupported_architecture);
    b = make_image(false);
    put16(b, opt, 0x20b);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
    b = make_image(false);
    put16(b, pe + 20, 31);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
    b = make_image(false);
    const std::size_t s = opt + 0xe0;
    put32(b, s + 12, 0xfffffff0);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::address_overflow);
    b = make_image(false);
    put32(b, opt + 28, 0xfffff000);
    assert(map_codeview_section_address(b, 1, 0).error == PeSectionAddressError::address_overflow);
    b = make_image(true);
    put64(b, opt + 24, std::numeric_limits<std::uint64_t>::max() - 0x1000);
    auto a = map_codeview_section_address(b, 1, 0);
    assert(a && a.address->preferred_va == std::numeric_limits<std::uint64_t>::max());
    assert(map_codeview_section_address(b, 1, 1).error == PeSectionAddressError::address_overflow);
    b = make_image(false);
    put32(b, s + 16, 0);
    put32(b, s + 20, 0);
    a = map_codeview_section_address(b, 1, 0);
    assert(a && !a.address->file_offset);
    b = make_image(false);
    put32(b, s + 20, 0);
    assert(parse_pe_address_sections(b).error == PeSectionAddressError::invalid_pe);
}

} // namespace

int main() {
    test_mapping();
    test_malformed_and_bounds();
}
