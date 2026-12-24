// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_line_v5.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {
using cx::debug::line_v5::decode;

void uleb(std::vector<std::uint8_t>& b, std::uint64_t v) {
    do {
        auto byte = static_cast<std::uint8_t>(v & 0x7f);
        v >>= 7;
        if (v) byte |= 0x80;
        b.push_back(byte);
    } while (v);
}
void fixed(std::vector<std::uint8_t>& b, std::uint64_t v, unsigned n) {
    for (unsigned i = 0; i < n; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void descriptors(std::vector<std::uint8_t>& b,
                 const std::vector<std::pair<std::uint64_t, std::uint64_t>>& ds) {
    uleb(b, ds.size());
    for (auto [content, form] : ds) { uleb(b, content); uleb(b, form); }
}

void offsets_in_both_string_sections() {
    // One directory using line_strp, then two file rows sharing the strp format.
    std::vector<std::uint8_t> fields;
    descriptors(fields, {{1, 0x1f}}); uleb(fields, 1); fixed(fields, 0, 4);
    descriptors(fields, {{1, 0x0e}, {2, 0x0f}}); uleb(fields, 2);
    fixed(fields, 0, 4); uleb(fields, 0); // first file: debug_str offset, directory zero
    fixed(fields, 4, 4); uleb(fields, 7);

    const std::vector<std::uint8_t> line_strings{'d','i','r',0};
    const std::vector<std::uint8_t> debug_strings{'a','.','c',0,'b','.','c',0};
    const auto got = decode(fields, line_strings, debug_strings, 4);
    assert(got);
    assert(got->directories == std::vector<std::string>{"dir"});
    assert(got->files.size() == 2);
    assert(got->files[0] == std::make_pair(std::string("a.c"), std::uint64_t(0)));
    assert(got->files[1] == std::make_pair(std::string("b.c"), std::uint64_t(7)));
}

void empty_tables_and_absent_directory() {
    std::vector<std::uint8_t> fields;
    descriptors(fields, {}); uleb(fields, 0);
    descriptors(fields, {{1, 0x08}}); uleb(fields, 1);
    const char name[] = "root.c";
    for (char c : name) fields.push_back(static_cast<std::uint8_t>(c));
    const auto got = decode(fields, {}, {}, 8);
    assert(got);
    assert(got->directories.empty());
    assert(got->files.size() == 1);
    assert(got->files[0].first == "root.c");
    assert(got->files[0].second == std::numeric_limits<std::uint64_t>::max());
}

void descriptor_order_and_data16_skip() {
    std::vector<std::uint8_t> fields;
    descriptors(fields, {{4, 0x05}, {1, 0x08}}); uleb(fields, 1);
    fixed(fields, 16, 2);
    const char dir[] = "ordered";
    for (char c : dir) fields.push_back(static_cast<std::uint8_t>(c));
    descriptors(fields, {{5, 0x1e}, {3, 0x0b}, {1, 0x08}, {2, 0x06}}); uleb(fields, 1);
    fields.insert(fields.end(), 16, 0x3c); // opaque MD5 bytes are skipped
    fields.push_back(9);                    // timestamp
    const char file[] = "f.c";
    for (char c : file) fields.push_back(static_cast<std::uint8_t>(c));
    fixed(fields, 1, 4);                    // directory index
    const auto got = decode(fields, {}, {}, 4);
    assert(got);
    assert(got->directories == std::vector<std::string>{"ordered"});
    assert(got->files.size() == 1 && got->files[0].first == "f.c");
    assert(got->files[0].second == 1);
}

void rejects_truncation_and_unsupported_forms() {
    std::vector<std::uint8_t> truncated;
    descriptors(truncated, {{1, 0x1f}}); uleb(truncated, 1); fixed(truncated, 1, 4);
    descriptors(truncated, {}); uleb(truncated, 0);
    assert(!decode(truncated, {}, {}, 4));

    std::vector<std::uint8_t> unsupported;
    descriptors(unsupported, {{1, 0x08}}); uleb(unsupported, 1);
    unsupported.push_back('x'); unsupported.push_back(0);
    descriptors(unsupported, {{1, 0x99}}); uleb(unsupported, 1);
    assert(!decode(unsupported, {}, {}, 4));
}
} // namespace

int main() {
    offsets_in_both_string_sections();
    empty_tables_and_absent_directory();
    descriptor_order_and_data16_skip();
    rejects_truncation_and_unsupported_forms();
}
