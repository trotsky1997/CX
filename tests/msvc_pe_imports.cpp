// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_pe_imports.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

namespace {
using namespace cx::msvc;
using cx::debug::PeArchitecture;

constexpr std::size_t pe = 0x80;
constexpr std::size_t opt = pe + 24;
constexpr std::size_t raw = 0x400;
constexpr std::uint32_t section_rva = 0x1000;
constexpr std::size_t normal = raw;
constexpr std::size_t delay = raw + 0x80;

void put16(std::string& b, std::size_t p, std::uint16_t v) {
    b.at(p) = static_cast<char>(v & 0xff);
    b.at(p + 1) = static_cast<char>(v >> 8);
}
void put32(std::string& b, std::size_t p, std::uint32_t v) {
    put16(b, p, static_cast<std::uint16_t>(v));
    put16(b, p + 2, static_cast<std::uint16_t>(v >> 16));
}
void put_string(std::string& b, std::size_t p, std::string_view s) {
    assert(p + s.size() < b.size());
    b.replace(p, s.size(), s.data(), s.size());
    b.at(p + s.size()) = '\0';
}
std::size_t dirs(bool wide) { return opt + (wide ? 112 : 96); }
std::size_t sections(bool wide) { return opt + (wide ? 240 : 224); }
void directory(std::string& b, bool wide, unsigned index,
               std::uint32_t rva, std::uint32_t size) {
    const auto p = dirs(wide) + index * 8;
    put32(b, p, rva);
    put32(b, p + 4, size);
}

// A complete file image with one section, two ordinary descriptors and one
// delay descriptor. All descriptor terminators are initially zero-filled.
std::string image(bool wide) {
    std::string b(0x800, '\0');
    put16(b, 0, 0x5a4d);
    put32(b, 0x3c, pe);
    put32(b, pe, 0x4550);
    put16(b, pe + 4, wide ? 0x8664 : 0x14c);
    put16(b, pe + 6, 1);
    put16(b, pe + 20, wide ? 240 : 224);
    put16(b, opt, wide ? 0x20b : 0x10b);
    // Both fixture architectures use a representable preferred image base.
    put32(b, opt + (wide ? 24 : 28), 0x400000);
    put32(b, opt + 32, 0x1000);
    put32(b, opt + 36, 0x200);
    put32(b, opt + 56, 0x2000);
    put32(b, opt + 60, raw);
    put32(b, dirs(wide) - 4, 16);
    const auto s = sections(wide);
    put_string(b, s, ".idata");
    put32(b, s + 8, 0x400);
    put32(b, s + 12, section_rva);
    put32(b, s + 16, 0x400);
    put32(b, s + 20, raw);
    directory(b, wide, 1, 0x1000, 60);
    directory(b, wide, 13, 0x1080, 64);
    put32(b, normal, 0x1180);
    put32(b, normal + 12, 0x1100);
    put32(b, normal + 20, 0x11a0);
    put32(b, normal + 20 + 12, 0x1120);
    put32(b, delay, 1);
    put32(b, delay + 4, 0x1140);
    put32(b, delay + 12, 0x11c0);
    put_string(b, raw + 0x100, "KERNEL32.dll");
    put_string(b, raw + 0x120, "VCRUNTIME140.dll");
    put_string(b, raw + 0x140, "optional.dll");
    return b;
}

void expect_error(const std::string& b) {
    const auto result = parse_pe_imports(b);
    assert(!result && !result.info && !result.error.empty());
}

void test_imports(bool wide) {
    const auto b = image(wide);
    const auto result = parse_pe_imports(b);
    assert(result && result.error.empty());
    assert(result.info->architecture == (wide ? PeArchitecture::x64 : PeArchitecture::x86));
    const auto& m = result.info->modules;
    assert(m.size() == 3);
    assert(m[0].dll == "KERNEL32.dll" && !m[0].delayed);
    assert(m[1].dll == "VCRUNTIME140.dll" && !m[1].delayed);
    assert(m[2].dll == "optional.dll" && m[2].delayed);

    auto legacy = b;
    put32(legacy, delay, 0);
    put32(legacy, delay + 4, 0x401140);
    const auto va = parse_pe_imports(legacy);
    assert(va && va.info->modules.size() == 3);
    assert(va.info->modules[2].dll == "optional.dll" && va.info->modules[2].delayed);

    auto duplicate = b;
    put32(duplicate, normal + 20 + 12, 0x1100);
    const auto dup = parse_pe_imports(duplicate);
    assert(dup && dup.info->modules.size() == 3);
    assert(dup.info->modules[0].dll == dup.info->modules[1].dll);
}

void test_absent(bool wide) {
    auto b = image(wide);
    directory(b, wide, 1, 0, 0);
    directory(b, wide, 13, 0, 0);
    auto result = parse_pe_imports(b);
    assert(result && result.info->modules.empty());
    put32(b, dirs(wide) - 4, 0);
    result = parse_pe_imports(b);
    assert(result && result.info->modules.empty());
    b = image(wide);
    put32(b, dirs(wide) - 4, 2);
    result = parse_pe_imports(b);
    assert(result && result.info->modules.size() == 2);
}

void test_invalid(bool wide) {
    auto b = image(wide);
    expect_error(b.substr(0, 0x90));
    expect_error(b.substr(0, b.size() - 1));
    b = image(wide);
    put32(b, dirs(wide) - 4, 17); // directory count exceeds optional header
    expect_error(b);
    b = image(wide);
    put16(b, pe + 20, wide ? 100 : 84); // lacks directory count
    expect_error(b);
    b = image(wide);
    directory(b, wide, 1, 0, 60);
    expect_error(b);
    b = image(wide);
    directory(b, wide, 13, 0x1080, 0);
    expect_error(b);
    b = image(wide);
    directory(b, wide, 1, 0xfffffff0u, 60);
    expect_error(b);
    b = image(wide);
    directory(b, wide, 1, 0x1000, 40); // no zero descriptor in declared range
    expect_error(b);
    b = image(wide);
    directory(b, wide, 13, 0x1080, 32);
    expect_error(b);
    b = image(wide);
    put32(b, normal + 12, 0);
    expect_error(b);
    b = image(wide);
    put32(b, normal + 12, 0x1400); // outside raw section
    expect_error(b);
    b = image(wide);
    put32(b, sections(wide) + 8, 0x500);
    put32(b, normal + 12, 0x1450); // virtual zero fill
    expect_error(b);
    b = image(wide);
    put32(b, normal + 12, 0x13ff);
    b.back() = 'X'; // no terminator before the raw section ends
    expect_error(b);
    b = image(wide);
    b[raw + 0x100] = '\0'; // empty DLL name
    expect_error(b);
    b = image(wide);
    put32(b, delay, 2); // unsupported attributes
    expect_error(b);
    b = image(wide);
    put32(b, delay, 0);
    put32(b, delay + 4, 0x3fffff); // VA below preferred base
    expect_error(b);
    b = image(wide);
    put32(b, delay, 0);
    put32(b, delay + 4, 0); // missing legacy VA
    expect_error(b);
}

void test_overlaps(bool wide) {
    // The second section aliases part of the first section's RVA range.
    auto b = image(wide);
    put16(b, pe + 6, 2);
    const auto s = sections(wide) + 40;
    put32(b, s + 8, 0x40);
    put32(b, s + 12, 0x1100);
    put32(b, s + 16, 0x40);
    put32(b, s + 20, 0x300);
    expect_error(b); // ambiguous DLL name
    b = image(wide);
    put16(b, pe + 6, 2);
    put32(b, s + 8, 0x10);
    put32(b, s + 12, 0x1020);
    // A virtual-only overlap also invalidates the descriptor range.
    expect_error(b);
    b = image(wide);
    put32(b, opt + 60, 0x1108); // header range overlaps the import section
    expect_error(b);
}

void test_header_names(bool wide) {
    auto b = image(wide);
    // File-backed header RVAs are supported when no section overlaps them.
    put_string(b, 0x300, "header.dll");
    put32(b, normal + 12, 0x300);
    auto result = parse_pe_imports(b);
    assert(result && result.info->modules[0].dll == "header.dll");
}

} // namespace

int main() {
    expect_error({});
    for (bool wide : {false, true}) {
        test_imports(wide);
        test_absent(wide);
        test_invalid(wide);
        test_overlaps(wide);
        test_header_names(wide);
    }
}
