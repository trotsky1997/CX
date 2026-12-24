// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_frame_locals.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace cx::debug;

// A complete DWARF4 CU with a subprogram, direct locals, a lexical block,
// a typedef/const/base type chain and an unsupported register location.
static DwarfDieIndexResult make_index() {
    const std::vector<std::uint8_t> abbrev = {
        1, 0x11, 1, 0, 0,                         // compile_unit
        2, 0x2e, 1, 0x11, 0x01, 0x12, 0x06,     // low_pc addr, high_pc data4
        0x40, 0x18, 0, 0,                         // frame_base exprloc
        3, 0x05, 0, 0x03, 0x08, 0x49, 0x13,     // parameter name, ref4
        0x02, 0x18, 0, 0,
        4, 0x34, 0, 0x03, 0x08, 0x49, 0x13,     // variable
        0x02, 0x18, 0, 0,
        5, 0x16, 0, 0x03, 0x08, 0x49, 0x13, 0, 0, // typedef
        6, 0x26, 0, 0x49, 0x13, 0, 0,            // const_type
        7, 0x24, 0, 0x03, 0x08, 0x0b, 0x0b,
        0x3e, 0x0b, 0, 0,                         // base_type
        8, 0x0b, 1, 0, 0,                         // lexical_block
        0
    };
    std::vector<std::uint8_t> info = {
        0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 8,       // DWARF32 header
        1,                                       // CU
        2, 0x00, 0x10, 0, 0, 0, 0, 0, 0,       // low_pc = 0x1000
        0x20, 0, 0, 0,                           // high_pc offset = 0x20
        1, 0x56                                  // frame_base = reg6
    };
    auto append_name = [&](const char* s) {
        while (*s) info.push_back(static_cast<std::uint8_t>(*s++));
        info.push_back(0);
    };
    auto append_u32 = [&](std::uint32_t n) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            info.push_back(static_cast<std::uint8_t>(n >> shift));
    };
    auto patch_u32 = [&](std::size_t pos, std::uint32_t n) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            info[pos + shift / 8] = static_cast<std::uint8_t>(n >> shift);
    };
    info.push_back(3);
    append_name("arg");
    const auto arg_ref = info.size();
    append_u32(0);
    info.insert(info.end(), {2, 0x91, 0x70}); // fbreg -16
    info.push_back(4);
    append_name("regvar");
    const auto var_ref = info.size();
    append_u32(0);
    info.insert(info.end(), {1, 0x50}); // register location
    info.push_back(8);
    info.push_back(4);
    append_name("nested");
    const auto nested_ref = info.size();
    append_u32(0);
    info.insert(info.end(), {2, 0x91, 0x7c, 0, 0});
    const auto typedef_offset = static_cast<std::uint32_t>(info.size());
    info.push_back(5);
    append_name("Count");
    const auto typedef_ref = info.size();
    append_u32(0);
    const auto const_offset = static_cast<std::uint32_t>(info.size());
    info.push_back(6);
    const auto const_ref = info.size();
    append_u32(0);
    const auto base_offset = static_cast<std::uint32_t>(info.size());
    info.push_back(7);
    append_name("int");
    info.insert(info.end(), {4, 0x05, 0}); // size, signed encoding, end CU
    patch_u32(arg_ref, typedef_offset);
    patch_u32(var_ref, typedef_offset);
    patch_u32(nested_ref, typedef_offset);
    patch_u32(typedef_ref, const_offset);
    patch_u32(const_ref, base_offset);
    patch_u32(0, static_cast<std::uint32_t>(info.size() - 4));
    return parse_dwarf_die_index(info, abbrev);
}

int main() {
    const auto index = make_index();
    assert(index);
    const auto plan = plan_dwarf_frame_locals(index, 0x101f);
    assert(plan.status == DwarfFrameLocalsStatus::ok);
    assert(plan.subprogram_offset);
    assert(plan.locals.size() == 2); // nested lexical variable excluded
    const auto& arg = plan.locals[0];
    assert(arg.name == "arg");
    assert(arg.type_name == "Count");
    assert(arg.size && *arg.size == 4);
    assert(arg.encoding == DwarfLocalEncoding::signed_integer);
    assert(arg.frame_offset && *arg.frame_offset == -16);
    assert(arg.unavailable_reason.empty());
    const auto& regvar = plan.locals[1];
    assert(regvar.name == "regvar");
    assert(!regvar.frame_offset && !regvar.unavailable_reason.empty());
    assert(plan_dwarf_frame_locals(index, 0x1020).status ==
           DwarfFrameLocalsStatus::subprogram_not_found);

    // Mutate parsed expression payloads to exercise malformed and multi-byte
    // operands without requiring another encoded CU.
    auto altered = index;
    for (auto& die : altered.dies) {
        if (die.tag != 0x05) continue;
        for (auto& a : die.attributes)
            if (a.name == 0x02) a.expression_bytes = {0x91, 0x9c, 0x7f}; // -100
    }
    auto negative = plan_dwarf_frame_locals(altered, 0x1000);
    assert(negative.locals[0].frame_offset && *negative.locals[0].frame_offset == -100);
    for (auto& die : altered.dies) {
        if (die.tag != 0x05) continue;
        for (auto& a : die.attributes)
            if (a.name == 0x02) a.expression_bytes = {0x91, 0x7f, 0x96};
    }
    const auto malformed = plan_dwarf_frame_locals(altered, 0x1000);
    assert(!malformed.locals[0].frame_offset && !malformed.locals[0].unavailable_reason.empty());
    for (auto& die : altered.dies) {
        if (die.tag != 0x2e) continue;
        for (auto& a : die.attributes)
            if (a.name == 0x40) a.expression_bytes = {0x56, 0x96};
    }
    const auto no_base = plan_dwarf_frame_locals(altered, 0x1000);
    assert(!no_base.locals[0].frame_offset &&
           no_base.locals[0].unavailable_reason == "frame base is not DW_OP_reg6");
}
