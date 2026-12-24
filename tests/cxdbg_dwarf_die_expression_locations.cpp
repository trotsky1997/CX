// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_die_index.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
using namespace cx::debug;

// One DWARF4 compilation unit containing a single DIE.
Bytes unit(const Bytes& attributes) {
    const std::uint32_t length = static_cast<std::uint32_t>(8 + attributes.size());
    Bytes b{static_cast<std::uint8_t>(length),
            static_cast<std::uint8_t>(length >> 8),
            static_cast<std::uint8_t>(length >> 16),
            static_cast<std::uint8_t>(length >> 24),
            4, 0, 0, 0, 0, 0, 8, 1};
    b.insert(b.end(), attributes.begin(), attributes.end());
    return b;
}

// Abbreviation 1, DW_TAG_variable, no children, one attribute.
Bytes abbrev(std::uint8_t name, std::uint8_t form) {
    return {1, 0x34, 0, name, form, 0, 0, 0};
}

void expression_locations() {
    const auto a = abbrev(0x02, 0x18); // DW_AT_location, DW_FORM_exprloc
    auto r = parse_dwarf_die_index(unit({3, 0x91, 0x7f, 0x06}), a);
    assert(r && r.dies.size() == 1);
    const auto& attr = r.dies[0].attributes.at(0);
    assert(attr.name == 0x02 && attr.form == 0x18);
    assert(attr.has_expression_value);
    assert((attr.expression_bytes == Bytes{0x91, 0x7f, 0x06}));
    assert(r.dies[0].offset == 11 && r.units[0].end_offset == 16);
    r = parse_dwarf_die_index(unit({0}), a);
    assert(r && r.dies[0].attributes[0].has_expression_value);
    assert(r.dies[0].attributes[0].expression_bytes.empty());
}

void truncated_and_limited() {
    const auto a = abbrev(0x02, 0x18);
    auto r = parse_dwarf_die_index(unit({3, 0x91}), a);
    assert(r.error == DwarfDieErrorCode::truncated_input);
    r = parse_dwarf_die_index(unit({0x80}), a);
    assert(r.error == DwarfDieErrorCode::truncated_input);
    r = parse_dwarf_die_index(unit({3, 1, 2, 3}), a, {}, 4096, 100, 100, 100, 2, 100);
    assert(r.error == DwarfDieErrorCode::resource_limit);
    auto info = unit({2, 1, 2});
    const auto second = unit({2, 3, 4});
    info.insert(info.end(), second.begin(), second.end());
    r = parse_dwarf_die_index(info, a, {}, 4096, 100, 100, 100, 2, 3);
    assert(r.error == DwarfDieErrorCode::resource_limit);
    r = parse_dwarf_die_index(info, a, {}, 4096, 100, 100, 100, 2, 4);
    assert(r && r.dies.size() == 2);
    assert(r.dies[1].offset == unit({2, 1, 2}).size() + 11);
}

void legacy_blocks() {
    for (const auto name : {std::uint8_t{0x02}, std::uint8_t{0x40}}) {
        for (const auto form : {std::uint8_t{0x03}, std::uint8_t{0x04},
                                std::uint8_t{0x09}, std::uint8_t{0x0a}}) {
            Bytes payload{2};
            if (form == 0x03) payload.push_back(0);
            if (form == 0x04) payload.insert(payload.end(), 3, 0);
            payload.insert(payload.end(), {0x91, 0x7f});
            auto r = parse_dwarf_die_index(unit(payload), abbrev(name, form));
            assert(r && r.dies[0].attributes[0].has_expression_value);
            assert((r.dies[0].attributes[0].expression_bytes == Bytes{0x91, 0x7f}));
        }
    }
}

void numeric_attributes() {
    const auto a = abbrev(0x0b, 0x05); // DW_AT_byte_size, DW_FORM_data2
    const auto r = parse_dwarf_die_index(unit({0x34, 0x12}), a);
    assert(r && r.dies.size() == 1);
    const auto& attr = r.dies[0].attributes.at(0);
    assert(attr.name == 0x0b && attr.form == 0x05);
    assert(attr.has_unsigned_value && attr.unsigned_value == 0x1234);
    assert(!attr.has_expression_value && attr.expression_bytes.empty());
}
} // namespace

int main() {
    expression_locations();
    truncated_and_limited();
    legacy_blocks();
    numeric_attributes();
}
