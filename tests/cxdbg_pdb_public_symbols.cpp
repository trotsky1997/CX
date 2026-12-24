// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pdb_public_symbols.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using namespace cx::debug::pdb;
using Bytes = std::vector<std::byte>;

void put16(Bytes& b, std::uint16_t v) {
    b.push_back(static_cast<std::byte>(v & 255));
    b.push_back(static_cast<std::byte>(v >> 8));
}
void put32(Bytes& b, std::uint32_t v) {
    put16(b, static_cast<std::uint16_t>(v));
    put16(b, static_cast<std::uint16_t>(v >> 16));
}
void name(Bytes& b, const std::string& s) {
    for (unsigned char c : s) b.push_back(static_cast<std::byte>(c));
    b.push_back(std::byte{0});
}
void record(Bytes& out, std::uint16_t kind, const Bytes& payload) {
    put16(out, static_cast<std::uint16_t>(payload.size() + 2));
    put16(out, kind);
    out.insert(out.end(), payload.begin(), payload.end());
}
Bytes public_payload() {
    Bytes b;
    put32(b, 3);
    put32(b, 0x12345678);
    put16(b, 7);
    name(b, "public_name");
    return b;
}
Bytes proc_payload() {
    Bytes b;
    put32(b, 0); // parent
    put32(b, 0); // end
    put32(b, 0); // next
    put32(b, 0x90);
    put32(b, 0); // debug start
    put32(b, 0); // debug end
    put32(b, 0x1000); // type
    put32(b, 0x3456);
    put16(b, 2);
    b.push_back(std::byte{0x81});
    name(b, "procedure");
    return b;
}

void test_supported_and_unknown() {
    Bytes b;
    record(b, 0x110e, public_payload());
    const auto global_offset = b.size();
    record(b, 0x1110, proc_payload());
    const auto local_offset = b.size();
    record(b, 0x110f, proc_payload());
    const auto unknown_offset = b.size();
    record(b, 0x0006, {});
    const auto r = parse_symbol_records(b);
    assert(r && r.symbols.size() == 3 && r.unsupported.size() == 1);
    const auto& pub = r.symbols[0];
    assert(pub.kind == SymbolKind::public32 && pub.name == "public_name");
    assert(pub.section == 7 && pub.offset == 0x12345678 && pub.flags == 3);
    assert(!pub.length && pub.record_offset == 0 && !pub.stream_index);
    const auto& global = r.symbols[1];
    assert(global.kind == SymbolKind::global_proc32 && global.name == "procedure");
    assert(global.section == 2 && global.offset == 0x3456 && global.length == 0x90);
    assert(global.flags == 0x81 && global.record_offset == global_offset);
    assert(r.symbols[2].kind == SymbolKind::local_proc32);
    assert(r.symbols[2].record_offset == local_offset);
    assert(r.unsupported[0].kind == 6 && r.unsupported[0].record_offset == unknown_offset);
}

void test_errors_and_limits() {
    assert(parse_symbol_records({}));
    Bytes b{std::byte{1}};
    assert(parse_symbol_records(b).error == SymbolError::truncated);
    b = {std::byte{1}, std::byte{0}, std::byte{0}};
    assert(parse_symbol_records(b).error == SymbolError::invalid_record);
    b = {std::byte{4}, std::byte{0}, std::byte{0x0e}, std::byte{0x11}};
    assert(parse_symbol_records(b).error == SymbolError::truncated);
    b = {std::byte{2}, std::byte{0}, std::byte{0x0e}, std::byte{0x11}};
    assert(parse_symbol_records(b).error == SymbolError::invalid_record);
    auto p = public_payload();
    p.pop_back();
    b.clear();
    record(b, 0x110e, p);
    assert(parse_symbol_records(b).error == SymbolError::unterminated_name);
    b.clear();
    record(b, 0x110e, public_payload());
    const auto second = b.size();
    record(b, 0x1110, proc_payload());
    SymbolLimits limits;
    limits.max_records = 1;
    auto r = parse_symbol_records(b, limits);
    assert(r.error == SymbolError::limit_exceeded && r.error_offset == second);
    assert(r.symbols.empty() && r.unsupported.empty());
    limits = {};
    limits.max_name_bytes = 2;
    assert(parse_symbol_records(b, limits).error == SymbolError::limit_exceeded);
    limits = {};
    limits.max_bytes = b.size() - 1;
    assert(parse_symbol_records(b, limits).error == SymbolError::limit_exceeded);
}

// Construct a small MSF 7 file with a DBI header and one shared symbol stream.
// The directory occupies block 3, DBI block 4, and symbols block 5.
Bytes make_pdb(bool malformed_symbol) {
    constexpr std::size_t block = 512;
    Bytes file(6 * block);
    const std::string magic = "Microsoft C/C++ MSF 7.00\r\n\x1a" "DS\0\0\0";
    // The signature has three trailing zero bytes.
    for (std::size_t i = 0; i < magic.size(); ++i)
        file[i] = static_cast<std::byte>(static_cast<unsigned char>(magic[i]));
    auto write = [&](std::size_t at, const Bytes& data) {
        for (std::size_t i = 0; i < data.size(); ++i) file[at + i] = data[i];
    };
    auto set32 = [&](std::size_t at, std::uint32_t value) {
        Bytes v;
        put32(v, value);
        write(at, v);
    };
    Bytes symbols;
    record(symbols, 0x110e, public_payload());
    if (malformed_symbol) symbols.pop_back();
    Bytes directory;
    put32(directory, 4);
    put32(directory, 0xffffffffu);
    put32(directory, 0xffffffffu);
    put32(directory, 0xffffffffu);
    put32(directory, 64);
    put32(directory, static_cast<std::uint32_t>(symbols.size()));
    // Stream 3 and stream 4 are present.
    directory[0] = std::byte{5};
    put32(directory, 4);
    put32(directory, 5);
    set32(32, block);
    set32(36, 1);
    set32(40, 6);
    set32(44, static_cast<std::uint32_t>(directory.size()));
    set32(48, 0);
    set32(52, 2);
    set32(2 * block, 3);
    write(3 * block, directory);
    set32(4 * block, 0xffffffffu); // DBI version signature
    set32(4 * block + 4, 19990903); // V70
    Bytes indices;
    put16(indices, 0xffff);
    put16(indices, 0);
    put16(indices, 0xffff);
    put16(indices, 0);
    put16(indices, 4);
    put16(indices, 0);
    write(4 * block + 12, indices);
    write(5 * block, symbols);
    return file;
}

void test_pdb() {
    auto file = make_pdb(false);
    auto r = read_pdb_symbols(file);
    assert(r && r.symbols.size() == 1);
    assert(r.symbols[0].name == "public_name");
    assert(r.symbols[0].stream_index == 4 && !r.symbols[0].module_index);
    file = make_pdb(true);
    r = read_pdb_symbols(file);
    assert(!r && r.error == SymbolError::truncated && r.stream_index == 4);
    assert(r.symbols.empty());
    r = read_pdb_symbols({});
    assert(!r && r.error == SymbolError::msf_error && r.msf_error);
}
} // namespace

int main() {
    test_supported_and_unknown();
    test_errors_and_limits();
    test_pdb();
}
