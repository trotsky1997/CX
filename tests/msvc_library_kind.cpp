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
Bytes short_import() {
    Bytes b(20, 0);
    put16(b, 2, 0xffff);
    put16(b, 6, 0x8664);
    put16(b, 18, 4); // IMPORT_OBJECT_NAME
    const std::string names("function\0example.dll\0", 21);
    put32(b, 12, static_cast<std::uint32_t>(names.size()));
    append(b, names);
    return b;
}
Bytes object(const std::string& section, const std::string& symbol, bool defined) {
    Bytes b(60, 0); // COFF header and one section header
    put16(b, 0, 0x8664);
    put16(b, 2, 1);
    put32(b, 8, 60);
    put32(b, 12, 1);
    assert(section.size() <= 8);
    std::copy(section.begin(), section.end(), b.begin() + 20);
    put32(b, 56, section == ".text" ? 0x60000020u : 0x40000040u);
    b.resize(78, 0);
    assert(symbol.size() <= 8);
    std::copy(symbol.begin(), symbol.end(), b.begin() + 60);
    put16(b, 72, defined ? 1 : 0);
    b[76] = 2; // external storage class
    b.resize(82, 0);
    put32(b, 78, 4);
    return b;
}
Bytes import_object() {
    // Long symbol name in the COFF string table.
    Bytes b = object(".idata$5", "", true);
    put32(b, 64, 4);
    const std::string symbol("__imp_function\0", 15);
    put32(b, 78, static_cast<std::uint32_t>(4 + symbol.size()));
    append(b, symbol);
    return b;
}
void expect_kind(const Bytes& b, const char* expected, bool complete = true) {
    const auto r = cx::msvc::classify_library(b);
    assert(r.at("libraryKind") == expected);
    assert(r.at("complete") == complete);
}

void test_import_and_static() {
    Bytes a = archive();
    member(a, "/", Bytes{0, 0, 0, 0});
    member(a, "short.obj/", short_import());
    expect_kind(a, "import");
    member(a, "static.obj/", object(".text", "__imp_fn", false));
    expect_kind(a, "mixed");
    const auto r = cx::msvc::classify_library(a);
    assert(r.at("counts").at("import") == 1);
    assert(r.at("counts").at("static") == 1);
    assert(r.at("counts").at("special") == 1);
    Bytes b = archive();
    member(b, "descriptor/", import_object());
    expect_kind(b, "import");
    Bytes c = archive();
    member(c, "plain.obj/", object(".text", "__imp_fn", false));
    expect_kind(c, "static");
}

void test_names() {
    Bytes a = archive();
    const std::string long_name = "a_very_long_object_name.obj/\n";
    member(a, "//", Bytes(long_name.begin(), long_name.end()));
    member(a, "/0", short_import());
    const auto r = cx::msvc::classify_library(a);
    assert(r.at("libraryKind") == "import");
    assert(r.at("members").at(1).at("name") == "a_very_long_object_name.obj");
    Bytes b = archive();
    Bytes extended;
    append(extended, "extended.obj");
    const auto obj = object(".text", "func", true);
    extended.insert(extended.end(), obj.begin(), obj.end());
    member(b, "#1/12", extended);
    expect_kind(b, "static");
}

void test_malformed() {
    expect_kind(Bytes{}, "unknown", false);
    expect_kind(archive(), "unknown");
    Bytes a = archive();
    member(a, "a.obj/", short_import());
    a.pop_back(); // The import payload has odd length and requires padding.
    expect_kind(a, "unknown", false);
    Bytes b = archive();
    auto malformed = short_import();
    put32(malformed, 12, 9999);
    member(b, "bad.obj/", malformed);
    expect_kind(b, "unknown", false);
    Bytes c = archive();
    member(c, "/999", short_import());
    expect_kind(c, "unknown", false);
    Bytes d = archive();
    auto bad_obj = object(".text", "func", true);
    put32(bad_obj, 8, 0xffffffffu);
    member(d, "bad.obj/", bad_obj);
    expect_kind(d, "unknown", false);
    Bytes e = archive();
    member(e, "unknown/", Bytes{1, 2, 3});
    member(e, "valid.obj/", short_import());
    expect_kind(e, "unknown", false);
}

void test_bigobj() {
    Bytes obj(96, 0);
    put16(obj, 2, 0xffff);
    put16(obj, 4, 2);
    put16(obj, 6, 0x8664);
    const Bytes id{0xc7,0xa1,0xba,0xd1,0xee,0xba,0xa9,0x4b,0xaf,0x20,0xfa,0xf6,0x6a,0xa4,0xdc,0xb8};
    std::copy(id.begin(), id.end(), obj.begin() + 12);
    put32(obj, 44, 1);
    const std::string text = ".text";
    std::copy(text.begin(), text.end(), obj.begin() + 56);
    put32(obj, 92, 0x60000020u);
    Bytes a = archive();
    member(a, "big.obj/", obj);
    expect_kind(a, "static");
}
} // namespace

int main() {
    test_import_and_static();
    test_names();
    test_malformed();
    test_bigobj();
}
