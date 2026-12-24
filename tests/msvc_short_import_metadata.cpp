// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_library_kind.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<unsigned char>;

void put16(Bytes& b, std::size_t p, std::uint16_t n) {
    b[p] = static_cast<unsigned char>(n);
    b[p + 1] = static_cast<unsigned char>(n >> 8);
}

void put32(Bytes& b, std::size_t p, std::uint32_t n) {
    put16(b, p, static_cast<std::uint16_t>(n));
    put16(b, p + 2, static_cast<std::uint16_t>(n >> 16));
}

void append(Bytes& b, const std::string& s) {
    b.insert(b.end(), s.begin(), s.end());
}

Bytes archive() {
    Bytes b;
    append(b, "!<arch>\n");
    return b;
}

void member(Bytes& b, const std::string& name, const Bytes& data) {
    assert(name.size() <= 16);
    std::string h = name;
    h.resize(16, ' ');
    h += std::string(12 + 6 + 6, ' ');
    h += "100644  ";
    std::string length = std::to_string(data.size());
    length.resize(10, ' ');
    h += length;
    h += "`\n";
    assert(h.size() == 60);
    append(b, h);
    b.insert(b.end(), data.begin(), data.end());
    if (data.size() & 1u) b.push_back('\n');
}

// IMPORT_OBJECT_HEADER followed by NUL-terminated strings.
Bytes short_import(const std::string& symbol, const std::string& dll,
                   unsigned type, unsigned name_type, std::uint16_t hint_or_ordinal,
                   const std::string& export_as = {}) {
    Bytes b(20, 0);
    put16(b, 2, 0xffff);
    put16(b, 6, 0x8664);
    put16(b, 16, hint_or_ordinal);
    put16(b, 18, static_cast<std::uint16_t>(type | (name_type << 2)));
    append(b, symbol);
    b.push_back(0);
    append(b, dll);
    b.push_back(0);
    if (name_type == 4) {
        append(b, export_as);
        b.push_back(0);
    }
    put32(b, 12, static_cast<std::uint32_t>(b.size() - 20));
    return b;
}

Bytes static_object() {
    // COFF header and one empty .text section with code characteristics.
    Bytes b(60, 0);
    put16(b, 0, 0x8664);
    put16(b, 2, 1);
    const std::string section = ".text";
    std::copy(section.begin(), section.end(), b.begin() + 20);
    put32(b, 56, 0x60000020u);
    return b;
}

void test_metadata() {
    Bytes b = archive();
    member(b, "code.obj/", short_import("function", "alpha.dll", 0, 1, 17));
    member(b, "data.obj/", short_import("variable", "beta.dll", 1, 0, 42));
    member(b, "const.obj/", short_import("alias", "alpha.dll", 2, 4, 9, "actual"));

    const auto r = cx::msvc::classify_library(b);
    assert(r.at("libraryKind") == "import");
    assert(r.at("complete") == true);
    assert(r.at("shortImportCount") == 3);
    const auto& dlls = r.at("importDlls");
    assert(dlls.is_array());
    assert(dlls.size() == 2);
    assert(std::count(dlls.begin(), dlls.end(), "alpha.dll") == 1);
    assert(std::count(dlls.begin(), dlls.end(), "beta.dll") == 1);

    const auto& members = r.at("members");
    assert(members.size() == 3);
    const auto& code = members.at(0).at("importObject");
    assert(code.at("symbol") == "function");
    assert(code.at("dll") == "alpha.dll");
    assert(code.at("importType") == "code");
    assert(code.at("nameType") == "name");
    assert(code.at("hint") == 17);

    const auto& data = members.at(1).at("importObject");
    assert(data.at("symbol") == "variable");
    assert(data.at("dll") == "beta.dll");
    assert(data.at("importType") == "data");
    assert(data.at("nameType") == "ordinal");
    assert(data.at("ordinal") == 42);

    const auto& constant = members.at(2).at("importObject");
    assert(constant.at("symbol") == "alias");
    assert(constant.at("dll") == "alpha.dll");
    assert(constant.at("importType") == "const");
    assert(constant.at("nameType") == "export-as");
    assert(constant.at("hint") == 9);
    assert(constant.at("exportAs") == "actual");
}

void test_mixed_and_truncated() {
    const auto valid = short_import("function", "alpha.dll", 0, 1, 0);
    Bytes mixed = archive();
    member(mixed, "code.obj/", valid);
    member(mixed, "plain.obj/", static_object());
    const auto m = cx::msvc::classify_library(mixed);
    assert(m.at("libraryKind") == "mixed");
    assert(m.at("complete") == true);
    assert(m.at("shortImportCount") == 1);
    assert(m.at("counts").at("import") == 1);
    assert(m.at("counts").at("static") == 1);

    auto truncated = short_import("alias", "beta.dll", 2, 4, 3, "actual");
    truncated.pop_back();
    // The archive member is complete, but its export-as string is unterminated.
    put32(truncated, 12, static_cast<std::uint32_t>(truncated.size() - 20));
    Bytes bad = archive();
    member(bad, "code.obj/", valid);
    member(bad, "bad.obj/", truncated);
    const auto r = cx::msvc::classify_library(bad);
    assert(r.at("libraryKind") == "unknown");
    assert(r.at("complete") == false);
    assert(r.at("shortImportCount") == 1);
    assert(r.at("importDlls").size() == 1);
    assert(r.at("importDlls").at(0) == "alpha.dll");
    assert(r.at("counts").at("unknown") == 1);
}
} // namespace

int main() {
    test_metadata();
    test_mixed_and_truncated();
}
