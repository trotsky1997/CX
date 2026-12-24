// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pe_exports.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

namespace {
using namespace cx::debug;

void put16(std::string& b, std::size_t p, std::uint16_t v) {
    b.at(p) = static_cast<char>(v & 0xff);
    b.at(p + 1) = static_cast<char>((v >> 8) & 0xff);
}
void put32(std::string& b, std::size_t p, std::uint32_t v) {
    put16(b, p, static_cast<std::uint16_t>(v));
    put16(b, p + 2, static_cast<std::uint16_t>(v >> 16));
}
void put_string(std::string& b, std::size_t p, std::string_view s) {
    b.replace(p, s.size(), s.data(), s.size());
    b.at(p + s.size()) = '\0';
}

// Construct a complete minimal file image. Section RVA 0x1000 maps to file
// offset 0x200. The export directory occupies RVA [0x1000, 0x1200).
std::string make_image(bool x64 = false) {
    std::string b(0x600, '\0');
    constexpr std::size_t pe = 0x80, opt = pe + 24;
    const std::uint16_t opt_size = x64 ? 240 : 224;
    const std::size_t section = opt + opt_size;
    put16(b, 0, 0x5a4d);
    put32(b, 0x3c, pe);
    put32(b, pe, 0x4550);
    put16(b, pe + 4, x64 ? 0x8664 : 0x14c);
    put16(b, pe + 6, 1);
    put16(b, pe + 20, opt_size);
    put16(b, pe + 22, 0x2102);
    put16(b, opt, x64 ? 0x20b : 0x10b);
    put32(b, opt + 32, 0x1000);
    put32(b, opt + 36, 0x200);
    put32(b, opt + 56, 0x2000);
    put32(b, opt + 60, 0x200);
    const auto dirs = opt + (x64 ? 112 : 96);
    put32(b, dirs - 4, 16);
    put32(b, dirs, 0x1000);
    put32(b, dirs + 4, 0x200);
    put_string(b, section, ".edata");
    put32(b, section + 8, 0x400);
    put32(b, section + 12, 0x1000);
    put32(b, section + 16, 0x400);
    put32(b, section + 20, 0x200);
    put32(b, section + 36, 0x40000040);

    constexpr std::size_t d = 0x200;
    put32(b, d + 12, 0x1080);
    put32(b, d + 16, 7);
    put32(b, d + 20, 4);
    put32(b, d + 24, 3);
    put32(b, d + 28, 0x1040);
    put32(b, d + 32, 0x1050);
    put32(b, d + 36, 0x1060);
    put32(b, 0x240, 0x1300); // named ordinary export
    put32(b, 0x244, 0x10c0); // forwarder
    put32(b, 0x248, 0);      // unused slot
    put32(b, 0x24c, 0x1350); // ordinal-only export
    put32(b, 0x250, 0x1090);
    put32(b, 0x254, 0x10a0);
    put32(b, 0x258, 0x10b0);
    put16(b, 0x260, 0);
    put16(b, 0x262, 0);
    put16(b, 0x264, 1);
    put_string(b, 0x280, "sample.dll");
    put_string(b, 0x290, "Alpha");
    put_string(b, 0x2a0, "AlphaAlias");
    put_string(b, 0x2b0, "Forward");
    put_string(b, 0x2c0, "OTHER.#42");
    return b;
}

void test_exports(bool x64) {
    auto b = make_image(x64);
    const auto result = parse_pe_exports(b);
    assert(result && result.error.empty());
    const auto& info = *result.info;
    assert(info.architecture == (x64 ? PeArchitecture::x64 : PeArchitecture::x86));
    assert(info.module_name == "sample.dll");
    assert(info.ordinal_base == 7);
    assert(info.exports.size() == 3);
    assert(info.exports[0].ordinal == 7 && info.exports[0].rva == 0x1300);
    assert(info.exports[0].names.size() == 2);
    assert(info.exports[0].names[0] == "Alpha");
    assert(info.exports[0].names[1] == "AlphaAlias");
    assert(!info.exports[0].forwarder);
    assert(info.exports[1].ordinal == 8);
    assert(info.exports[1].names.size() == 1 && info.exports[1].names[0] == "Forward");
    assert(info.exports[1].forwarder && *info.exports[1].forwarder == "OTHER.#42");
    assert(info.exports[2].ordinal == 10 && info.exports[2].rva == 0x1350);
    assert(info.exports[2].names.empty() && !info.exports[2].forwarder);
}

void expect_error(const std::string& b) {
    const auto result = parse_pe_exports(b);
    assert(!result && !result.error.empty());
}

void test_errors() {
    expect_error({});
    auto b = make_image();
    expect_error(b.substr(0, 0x90));
    put32(b, 0x200 + 20, 0xffffffffu);
    expect_error(b);
    b = make_image();
    put32(b, 0x200 + 16, 0xffffffffu);
    expect_error(b);
    b = make_image();
    put16(b, 0x260, 4);
    expect_error(b);
    b = make_image();
    put16(b, 0x260, 2); // name refers to an unused EAT slot
    expect_error(b);
    b = make_image();
    put32(b, 0x200 + 28, 0x13ff); // table crosses raw section end
    expect_error(b);
    b = make_image();
    put32(b, 0x250, 0x1400); // outside file-backed section
    expect_error(b);
    b = make_image();
    put32(b, 0x244, 0x11ff);
    b[0x3ff] = 'X'; // forwarder lacks a terminator inside the directory
    expect_error(b);
    b = make_image();
    put32(b, 0x98 + 96 + 4, 0xffffffffu);
    expect_error(b);
    b = make_image();
    PeExportLimits limits;
    limits.max_functions = 3;
    auto result = parse_pe_exports(b, limits);
    assert(!result && !result.error.empty());
    limits = {};
    limits.max_names = 2;
    assert(!parse_pe_exports(b, limits));
    limits = {};
    limits.max_string_bytes = 4;
    assert(!parse_pe_exports(b, limits));
    limits = {};
    limits.max_total_string_bytes = 15;
    assert(!parse_pe_exports(b, limits));
    limits = {};
    limits.max_string_bytes = 10; // longest fixture string is AlphaAlias
    assert(parse_pe_exports(b, limits));
}

void test_absent_directory() {
    auto b = make_image();
    put32(b, 0x98 + 96, 0);
    put32(b, 0x98 + 100, 0);
    const auto result = parse_pe_exports(b);
    assert(result && result.info->exports.empty());
    b = make_image();
    put32(b, 0x98 + 92, 0);
    const auto no_directories = parse_pe_exports(b);
    assert(no_directories && no_directories.info->exports.empty());
}
} // namespace

int main() {
    test_exports(false);
    test_exports(true);
    test_errors();
    test_absent_directory();
}
