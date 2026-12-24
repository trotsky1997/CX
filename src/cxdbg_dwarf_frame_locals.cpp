// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_frame_locals.hpp"

#include <cstddef>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace cx::debug {
namespace {

constexpr std::size_t no_index = static_cast<std::size_t>(-1);

const DwarfDieAttribute* attribute(const DwarfDie& die, std::uint64_t name) {
    const DwarfDieAttribute* found = nullptr;
    for (const auto& a : die.attributes) {
        if (a.name != name) continue;
        if (found) return nullptr;
        found = &a;
    }
    return found;
}

std::optional<std::uint64_t> number(const DwarfDieAttribute* a) {
    if (!a) return {};
    if (a->has_unsigned_value) return a->unsigned_value;
    if (a->has_signed_value && a->signed_value >= 0)
        return static_cast<std::uint64_t>(a->signed_value);
    return {};
}

bool constant_form(std::uint64_t form) {
    return form == 0x05 || form == 0x06 || form == 0x07 || form == 0x0b ||
           form == 0x0d || form == 0x0f || form == 0x21;
}

bool contains_pc(const DwarfDie& die, std::uint64_t pc) {
    const auto* low = attribute(die, 0x11); // DW_AT_low_pc
    const auto* high = attribute(die, 0x12); // DW_AT_high_pc
    if (!low || low->form != 0x01 || !low->has_unsigned_value || !high)
        return false;
    const auto begin = low->unsigned_value;
    std::uint64_t end;
    if (high->form == 0x01 && high->has_unsigned_value) {
        end = high->unsigned_value;
    } else {
        if (!constant_form(high->form)) return false;
        const auto length = number(high);
        if (!length || *length > std::numeric_limits<std::uint64_t>::max() - begin)
            return false;
        end = begin + *length;
    }
    return begin <= pc && pc < end;
}

bool expression_form(std::uint64_t form) {
    return form == 0x03 || form == 0x04 || form == 0x09 ||
           form == 0x0a || form == 0x18;
}

// DwarfDieAttribute::expression_bytes is supplied by the DIE index parser.
// It contains the block payload without the encoded block length.
bool frame_base_is_rbp(const DwarfDie& die) {
    const auto* base = attribute(die, 0x40); // DW_AT_frame_base
    return base && expression_form(base->form) &&
           base->expression_bytes.size() == 1 && base->expression_bytes[0] == 0x56;
}

// Decode a complete signed 64-bit LEB128 operand, rejecting overflow and
// trailing operations. DW_OP_fbreg is followed by exactly one SLEB128.
std::optional<std::int64_t> frame_offset(const DwarfDieAttribute* location) {
    if (!location || !expression_form(location->form)) return {};
    const auto& bytes = location->expression_bytes;
    if (bytes.size() < 2 || bytes.size() > 11 || bytes[0] != 0x91) return {};
    std::uint64_t bits = 0;
    for (std::size_t i = 1; i < bytes.size(); ++i) {
        const auto byte = bytes[i];
        const auto payload = static_cast<std::uint64_t>(byte & 0x7f);
        const unsigned shift = static_cast<unsigned>((i - 1) * 7);
        if (shift == 63 && payload != 0 && payload != 0x7f) return {};
        bits |= (payload & (shift == 63 ? 1ULL : 0x7fULL)) << shift;
        if ((byte & 0x80) == 0) {
            if (i + 1 != bytes.size()) return {};
            if (shift < 63 && (byte & 0x40)) bits |= (~std::uint64_t{0}) << (shift + 7);
            std::int64_t value;
            static_assert(sizeof(value) == sizeof(bits), "64-bit integers required");
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }
    }
    return {};
}

using OffsetMap = std::unordered_map<std::uint64_t, std::size_t>;

const DwarfDie* resolve_type(const DwarfDieIndexResult& index, const OffsetMap& offsets,
                             const DwarfDie& source, const DwarfDieAttribute* ref) {
    if (!ref) return nullptr;
    const auto value = number(ref);
    if (!value) return nullptr;
    std::uint64_t target = *value;
    const bool relative = ref->form >= 0x11 && ref->form <= 0x15;
    if (relative) {
        if (source.unit_index >= index.units.size()) return nullptr;
        const auto& unit = index.units[source.unit_index];
        if (target > std::numeric_limits<std::uint64_t>::max() - unit.offset)
            return nullptr;
        target += unit.offset;
        if (target >= unit.end_offset) return nullptr;
    } else if (ref->form != 0x10) {
        return nullptr;
    }
    const auto it = offsets.find(target);
    if (it == offsets.end() || it->second == no_index) return nullptr;
    const auto& die = index.dies[it->second];
    if (relative && die.unit_index != source.unit_index) return nullptr;
    return &die;
}

bool describe_type(const DwarfDieIndexResult& index, const OffsetMap& offsets,
                   const DwarfDie& local, DwarfFrameLocal& out) {
    const DwarfDie* current = &local;
    std::unordered_set<std::uint64_t> seen;
    constexpr unsigned max_type_links = 16;
    for (unsigned depth = 0; depth < max_type_links; ++depth) {
        current = resolve_type(index, offsets, *current, attribute(*current, 0x49));
        if (!current || !seen.insert(current->offset).second) return false;
        if (out.type_name.empty()) {
            const auto* name = attribute(*current, 0x03);
            if (name && name->has_string_value) out.type_name = name->string_value;
        }
        if (current->tag == 0x16 || current->tag == 0x26 || current->tag == 0x35)
            continue; // typedef, const_type, volatile_type
        if (current->tag != 0x24) return false; // base_type
        const auto size = number(attribute(*current, 0x0b));
        const auto encoding = number(attribute(*current, 0x3e));
        if (!size || !encoding) return false;
        out.size = *size;
        const bool integer_size = *size == 1 || *size == 2 || *size == 4 || *size == 8;
        switch (*encoding) {
        case 0x05: // DW_ATE_signed
            if (integer_size) out.encoding = DwarfLocalEncoding::signed_integer;
            break;
        case 0x06: // DW_ATE_signed_char
            if (*size == 1) out.encoding = DwarfLocalEncoding::signed_integer;
            break;
        case 0x07: // DW_ATE_unsigned
            if (integer_size) out.encoding = DwarfLocalEncoding::unsigned_integer;
            break;
        case 0x08: // DW_ATE_unsigned_char
            if (*size == 1) out.encoding = DwarfLocalEncoding::unsigned_integer;
            break;
        case 0x02: // DW_ATE_boolean
            if (integer_size) out.encoding = DwarfLocalEncoding::boolean;
            break;
        case 0x04: // DW_ATE_float
            if (*size == 4 || *size == 8) out.encoding = DwarfLocalEncoding::floating_point;
            break;
        default: break;
        }
        return out.encoding != DwarfLocalEncoding::unknown;
    }
    return false;
}

} // namespace

DwarfFrameLocalsPlan plan_dwarf_frame_locals(const DwarfDieIndexResult& index,
                                             std::uint64_t link_time_pc) {
    DwarfFrameLocalsPlan plan;
    if (!index) {
        plan.status = DwarfFrameLocalsStatus::invalid_index;
        return plan;
    }
    std::size_t subprogram = no_index;
    for (std::size_t i = 0; i < index.dies.size(); ++i) {
        const auto& die = index.dies[i];
        if (die.tag != 0x2e || !contains_pc(die, link_time_pc)) continue;
        if (subprogram != no_index) {
            plan.status = DwarfFrameLocalsStatus::ambiguous_subprogram;
            return plan;
        }
        subprogram = i;
    }
    if (subprogram == no_index) {
        plan.status = DwarfFrameLocalsStatus::subprogram_not_found;
        return plan;
    }
    const auto& function = index.dies[subprogram];
    plan.subprogram_offset = function.offset;
    const bool rbp = frame_base_is_rbp(function);
    OffsetMap offsets;
    for (std::size_t i = 0; i < index.dies.size(); ++i) {
        const auto inserted = offsets.emplace(index.dies[i].offset, i);
        if (!inserted.second) inserted.first->second = no_index;
    }
    std::unordered_set<std::size_t> visited;
    for (const auto child : function.children) {
        if (child >= index.dies.size() || !visited.insert(child).second) continue;
        const auto& die = index.dies[child];
        if (die.parent_index != subprogram || die.unit_index != function.unit_index ||
            (die.tag != 0x05 && die.tag != 0x34)) continue;
        const auto* name = attribute(die, 0x03);
        if (!name || !name->has_string_value || name->string_value.empty()) continue;
        const auto declaration = number(attribute(die, 0x3c));
        if (declaration && *declaration != 0) continue;
        DwarfFrameLocal local;
        local.name = name->string_value;
        const bool supported_type = describe_type(index, offsets, die, local);
        const auto* location = attribute(die, 0x02); // DW_AT_location
        const auto offset = frame_offset(location);
        if (!rbp) local.unavailable_reason = "frame base is not DW_OP_reg6";
        else if (!location) local.unavailable_reason = "location is missing";
        else if (!offset) local.unavailable_reason = "location is not a single DW_OP_fbreg with a valid SLEB128 operand";
        else if (!supported_type) local.unavailable_reason = "type is unresolved or unsupported";
        else local.frame_offset = *offset;
        plan.locals.push_back(std::move(local));
    }
    return plan;
}

} // namespace cx::debug
