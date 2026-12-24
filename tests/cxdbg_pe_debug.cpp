// SPDX-License-Identifier: Apache-2.0
// Source-only hand-built fixture; no executable artifact is read or run.
#include "../src/cxdbg_pe_debug.hpp"

#include <cassert>
#include <cstdint>
#include <string>

namespace {

void put16(std::string& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<char>(v); b[at + 1] = static_cast<char>(v >> 8);
}
void put32(std::string& b, std::size_t at, std::uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b[at + i] = static_cast<char>(v >> (8 * i));
}
void put64(std::string& b, std::size_t at, std::uint64_t v) {
    for (unsigned i = 0; i < 8; ++i) b[at + i] = static_cast<char>(v >> (8 * i));
}

std::string fixture() {
    std::string b(0x600, '\0');
    put16(b, 0, 0x5a4d); put32(b, 0x3c, 0x80); put32(b, 0x80, 0x00004550);
    const std::size_t coff = 0x84;
    put16(b, coff, 0x8664); put16(b, coff + 2, 1); put16(b, coff + 16, 240);
    const std::size_t opt = coff + 20;
    put16(b, opt, 0x20b); put64(b, opt + 24, 0x140000000ull);
    put32(b, opt + 60, 0x200); put32(b, opt + 108, 16);
    // Debug data-directory (index 6): RVA 0x1000, one 28-byte entry.
    put32(b, opt + 112 + 6 * 8, 0x1000); put32(b, opt + 112 + 6 * 8 + 4, 28);
    const std::size_t sec = opt + 240;
    b.replace(sec, 8, ".rdata\0\0", 8);
    put32(b, sec + 8, 0x200); put32(b, sec + 12, 0x1000);
    put32(b, sec + 16, 0x400); put32(b, sec + 20, 0x200);
    const std::size_t dir = 0x200;
    put32(b, dir + 12, 2); put32(b, dir + 16, 44);
    put32(b, dir + 20, 0x1020); put32(b, dir + 24, 0x220);
    const std::size_t rsds = 0x220;
    b.replace(rsds, 4, "RSDS");
    for (unsigned i = 0; i < 16; ++i) b[rsds + 4 + i] = static_cast<char>(i);
    put32(b, rsds + 20, 7);
    b.replace(rsds + 24, 18, "project.pdb\0", 12);
    return b;
}

} // namespace

int main() {
    const auto bytes = fixture();
    const auto parsed = cx::debug::parse_pe_debug(bytes);
    assert(parsed);
    assert(parsed.info->architecture == cx::debug::PeArchitecture::x64);
    assert(parsed.info->image_base == 0x140000000ull);
    assert(parsed.info->sections.size() == 1);
    assert(parsed.info->sections[0].name == ".rdata");
    assert(parsed.info->debug_entries.size() == 1);
    assert(parsed.info->rsds.has_value());
    assert(parsed.info->rsds->age == 7);
    assert(parsed.info->rsds->pdb_path == "project.pdb");

    const auto truncated = cx::debug::parse_pe_debug(std::string_view(bytes).substr(0, 0x90));
    assert(!truncated);
}
