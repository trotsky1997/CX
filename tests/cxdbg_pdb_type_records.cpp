// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pdb_type_records.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

using namespace cx::debug::pdb;
namespace {
void put16(std::vector<std::byte>& b, std::uint16_t v) {
    b.push_back(std::byte(v & 255)); b.push_back(std::byte(v >> 8));
}
void put32(std::vector<std::byte>& b, std::uint32_t v) {
    put16(b, std::uint16_t(v)); put16(b, std::uint16_t(v >> 16));
}
void patch32(std::vector<std::byte>& b, std::size_t p, std::uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b[p + i] = std::byte((v >> (8 * i)) & 255);
}
std::vector<std::byte> fixture(bool align = false) {
    std::vector<std::byte> b;
    put32(b, 20040203); put32(b, 56); put32(b, 0x1000); put32(b, 0x1005); put32(b, 0);
    put16(b, 0xffff); put16(b, 0xffff);
    for (int i = 0; i < 8; ++i) put32(b, 0);
    auto record = [&](std::uint16_t kind, const std::vector<std::byte>& payload) {
        put16(b, std::uint16_t(payload.size() + 2)); put16(b, kind);
        b.insert(b.end(), payload.begin(), payload.end());
    };
    std::vector<std::byte> p;
    put32(p, 0x74); put32(p, 0x1000); record(0x1002, p); // pointer to int
    p.clear(); put32(p, 0x74); put16(p, 1);
    if (align) { p.push_back(std::byte{0xf2}); p.push_back(std::byte{0xf1}); }
    record(0x1001, p); // const int
    p.clear(); put32(p, 2); put32(p, 0x74); put32(p, 0x1001); record(0x1201, p);
    p.clear(); put32(p, 0x74); p.push_back(std::byte{0}); p.push_back(std::byte{0});
    put16(p, 2); put32(p, 0x1002); record(0x1008, p);
    p.clear(); p.push_back(std::byte{0xaa}); p.push_back(std::byte{0x55}); record(0x7777, p);
    patch32(b, 16, static_cast<std::uint32_t>(b.size() - 56));
    return b;
}
}

int main() {
    auto bytes = fixture();
    auto parsed = read_tpi(bytes);
    assert(std::holds_alternative<TpiStream>(parsed));
    const auto& s = std::get<TpiStream>(parsed);
    assert(s.header.type_index_begin == 0x1000 && s.header.type_index_end == 0x1005);
    assert(s.records.size() == 5);
    assert(s.records[0].type_index == 0x1000);
    assert(std::get<PointerRecord>(s.records[0].value).type == 0x74);
    assert(std::get<ModifierRecord>(s.records[1].value).attributes == 1);
    const auto& args = std::get<ArgListRecord>(s.records[2].value);
    assert(args.arguments.size() == 2 && args.arguments[1] == 0x1001);
    const auto& proc = std::get<ProcedureRecord>(s.records[3].value);
    assert(proc.parameter_count == 2 && proc.argument_list == 0x1002);
    const auto& unknown = std::get<UnknownRecord>(s.records[4].value);
    assert(unknown.kind == 0x7777 && unknown.raw.size() == 4);
    const auto aligned = read_tpi(fixture(true));
    assert(std::holds_alternative<TpiStream>(aligned));
    assert(std::get<ModifierRecord>(std::get<TpiStream>(aligned).records[1].value).attributes == 1);
    auto short_stream = read_tpi(std::span<const std::byte>(bytes.data(), 20));
    assert(std::holds_alternative<TpiError>(short_stream));
    auto malformed = bytes; patch32(malformed, 16, 0xffffffffu);
    assert(std::holds_alternative<TpiError>(read_tpi(malformed)));
}
