// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pdb_dbi.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
using namespace cx::debug::pdb;

void put16(Bytes& b, std::size_t p, std::uint16_t v) {
    b[p] = static_cast<std::uint8_t>(v);
    b[p + 1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(Bytes& b, std::size_t p, std::uint32_t v) {
    put16(b, p, static_cast<std::uint16_t>(v));
    put16(b, p + 2, static_cast<std::uint16_t>(v >> 16));
}

Bytes header() {
    Bytes b(64);
    put32(b, 0, 0xffffffffu);
    put32(b, 4, 19990903u);
    put32(b, 8, 1);
    put16(b, 12, 0xffff);
    put16(b, 16, 0xffff);
    put16(b, 20, 0xffff);
    return b;
}

Bytes fixture() {
    auto b = header();
    put32(b, 24, 72); // 64-byte record, "m\0o\0", four padding bytes.
    put32(b, 28, 2);
    put32(b, 52, 2);
    put32(b, 48, 4);
    b.resize(64 + 72);
    put16(b, 68, 2);
    put32(b, 72, 0xfffffff0u);
    put32(b, 76, 32);
    put32(b, 80, 0x60000020u);
    put16(b, 84, 3);
    put32(b, 88, 123);
    put32(b, 92, 456);
    put16(b, 96, 1);
    put16(b, 98, 7);
    put32(b, 100, 12);
    put32(b, 104, 4);
    put32(b, 108, 8);
    put16(b, 112, 2);
    put32(b, 120, 9);
    put32(b, 124, 10);
    b[128] = 'm';
    b[130] = 'o';
    b.insert(b.end(), {0xaa, 0xbb, 0xcc, 0xdd, 5, 0, 0xff, 0xff});
    return b;
}

void test_empty() {
    const auto r = read_dbi(header());
    assert(r.status == DbiStatus::ok && r.header);
    assert(r.modules.empty() && r.debug_streams.empty());
    assert(!r.header->global_stream);
    assert(read_dbi(nullptr, 0).status == DbiStatus::invalid);
}

void test_module() {
    const auto r = read_dbi(fixture());
    assert(r.status == DbiStatus::ok && r.modules.size() == 1);
    const auto& m = r.modules[0];
    assert(m.module_name == "m" && m.object_name == "o");
    assert(m.symbol_stream == 7 && m.flags == 1);
    assert(m.symbol_bytes == 12 && m.c11_bytes == 4 && m.c13_bytes == 8);
    assert(m.source_file_count == 2 && m.source_name_index == 9 && m.pdb_name_index == 10);
    assert(m.contribution.section == 2 && m.contribution.offset == -16);
    assert(m.contribution.size == 32 && m.contribution.characteristics == 0x60000020u);
    assert(m.contribution.module_index == 3);
    assert(m.contribution.data_crc == 123 && m.contribution.relocation_crc == 456);
    assert(r.debug_streams.size() == 2 && r.debug_streams[0] == 5);
    assert(!r.debug_streams[1]);
}

void test_errors() {
    auto b = fixture();
    for (std::size_t n = 0; n < b.size(); ++n) {
        const auto r = read_dbi(b.data(), n);
        assert(r.status == DbiStatus::invalid && r.modules.empty());
    }
    b = header();
    put32(b, 4, 42);
    auto r = read_dbi(b);
    assert(r.status == DbiStatus::unsupported_version && r.header->version == 42);
    put32(b, 0, 0);
    assert(read_dbi(b).status == DbiStatus::invalid);
    b = header();
    put32(b, 24, 0xffffffffu);
    assert(read_dbi(b).error_offset == 24);
    b = header();
    put32(b, 48, 1);
    b.push_back(0);
    assert(read_dbi(b).status == DbiStatus::invalid);
    b = fixture();
    put32(b, 24, 66);
    assert(read_dbi(b).status == DbiStatus::invalid);
    b = fixture();
    put32(b, 24, 68);
    b.resize(132);
    b[128] = b[129] = b[130] = b[131] = 'x';
    assert(read_dbi(b).status == DbiStatus::invalid);
    b = fixture();
    put32(b, 24, 70);
    b.resize(134);
    assert(read_dbi(b).status == DbiStatus::invalid);
}

void test_second_version() {
    auto b = fixture();
    put32(b, 4, 20091201u);
    put16(b, 98, 0xffff);
    const auto r = read_dbi(b);
    assert(r.status == DbiStatus::ok && !r.modules[0].symbol_stream);
}
} // namespace

int main() {
    test_empty();
    test_module();
    test_errors();
    test_second_version();
}
