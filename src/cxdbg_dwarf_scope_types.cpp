// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_scope_types.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <utility>

namespace cx::debug {
namespace {
constexpr std::size_t no_index = static_cast<std::size_t>(-1);

bool is_scope(std::uint64_t tag) {
    switch (tag) {
    case 0x01: // array_type
    case 0x02: // class_type
    case 0x0b: // lexical_block
    case 0x11: // compile_unit
    case 0x13: // structure_type
    case 0x17: // union_type
    case 0x1e: // module
    case 0x2e: // subprogram
    case 0x39: // namespace
    case 0x3c: // partial_unit
    case 0x3d: // imported_unit is not a scope
        return tag != 0x3d;
    default:
        return false;
    }
}

std::optional<std::uint64_t> number(const DwarfDieAttribute& a) {
    if (a.has_unsigned_value) return a.unsigned_value;
    if (a.has_signed_value && a.signed_value >= 0)
        return static_cast<std::uint64_t>(a.signed_value);
    return {};
}

std::optional<std::string> die_name(const DwarfDie& die) {
    for (const auto& a : die.attributes)
        if (a.name == 0x03 && a.has_string_value) return a.string_value;
    return {};
}

bool reference_form(std::uint64_t form) {
    return form == 0x10 || (form >= 0x11 && form <= 0x15) ||
           form == 0x1c || form == 0x20 || form == 0x24 || form == 0x1f20;
}

bool reference_attribute(std::uint64_t attr) {
    return attr == 0x49 || // type
           attr == 0x47 || // specification
           attr == 0x31 || // abstract_origin
           attr == 0x1d || // containing_type
           attr == 0x01;   // sibling
}

bool follow_reference(std::uint64_t attr) {
    return attr == 0x49 || attr == 0x47 || attr == 0x31 || attr == 0x1d;
}

using OffsetMap = std::unordered_map<std::uint64_t, std::vector<std::size_t>>;

struct Resolution {
    DwarfScopeReference reference;
    std::size_t target = no_index;
};

Resolution resolve(const DwarfDieIndexResult& index, const OffsetMap& offsets,
                   const DwarfDie& die, const DwarfDieAttribute& a) {
    Resolution r;
    auto& ref = r.reference;
    ref.attribute = a.name;
    ref.form = a.form;
    ref.encoded_value = number(a);
    if (a.form != 0x10 && !(a.form >= 0x11 && a.form <= 0x15)) {
        ref.status = DwarfScopeReferenceStatus::unsupported_form;
        return r;
    }
    if (!ref.encoded_value) return r;
    const bool relative = a.form != 0x10;
    std::uint64_t target = *ref.encoded_value;
    if (relative) {
        if (die.unit_index >= index.units.size()) {
            ref.status = DwarfScopeReferenceStatus::invalid_unit;
            return r;
        }
        const auto& unit = index.units[die.unit_index];
        if (target > std::numeric_limits<std::uint64_t>::max() - unit.offset) {
            ref.status = DwarfScopeReferenceStatus::offset_overflow;
            return r;
        }
        target += unit.offset;
        ref.target_offset = target;
        if (target < unit.offset || target >= unit.end_offset) {
            ref.status = DwarfScopeReferenceStatus::target_not_found;
            return r;
        }
    }
    ref.target_offset = target;
    const auto it = offsets.find(target);
    if (it == offsets.end()) {
        ref.status = DwarfScopeReferenceStatus::target_not_found;
        return r;
    }
    for (const auto candidate : it->second) {
        if (relative && index.dies[candidate].unit_index != die.unit_index) continue;
        if (r.target != no_index) {
            r.target = no_index;
            ref.status = DwarfScopeReferenceStatus::ambiguous_target;
            return r;
        }
        r.target = candidate;
    }
    ref.status = r.target == no_index ? DwarfScopeReferenceStatus::target_not_found
                                      : DwarfScopeReferenceStatus::resolved;
    return r;
}

DwarfScopeDie describe(const DwarfDie& die) {
    DwarfScopeDie out;
    out.offset = die.offset;
    out.tag = die.tag;
    out.name = die_name(die);
    for (const auto& a : die.attributes) {
        switch (a.name) {
        case 0x3a: out.source.file = number(a); break;
        case 0x3b: out.source.line = number(a); break;
        case 0x39: out.source.column = number(a); break;
        case 0x3c:
            if (const auto value = number(a)) out.source.declaration = *value != 0;
            break;
        default: break;
        }
    }
    return out;
}
} // namespace

DwarfScopeTypesResult describe_dwarf_scope_types(
    const DwarfDieIndexResult& index, std::uint64_t die_offset) {
    DwarfScopeTypesResult result;
    result.offset = die_offset;
    if (!index) {
        result.status = DwarfScopeQueryStatus::invalid_index;
        return result;
    }
    OffsetMap offsets;
    for (std::size_t i = 0; i < index.dies.size(); ++i)
        offsets[index.dies[i].offset].push_back(i);
    const auto root_it = offsets.find(die_offset);
    if (root_it == offsets.end()) {
        result.status = DwarfScopeQueryStatus::offset_not_found;
        return result;
    }
    if (root_it->second.size() != 1) {
        result.status = DwarfScopeQueryStatus::ambiguous_offset;
        return result;
    }
    const auto root = root_it->second.front();
    std::vector<bool> ancestors(index.dies.size(), false);
    ancestors[root] = true;
    auto parent = index.dies[root].parent_index;
    while (parent != no_index) {
        if (parent >= index.dies.size() || ancestors[parent]) {
            result.invalid_tree = true;
            break;
        }
        ancestors[parent] = true;
        const auto& die = index.dies[parent];
        if (is_scope(die.tag)) result.parents.push_back({die.offset, die.tag, die_name(die)});
        parent = die.parent_index;
    }
    std::reverse(result.parents.begin(), result.parents.end());

    // Build the reachable graph once, retaining indices for cycle detection.
    struct Edge { std::size_t target; std::size_t reference; };
    std::vector<std::vector<Edge>> edges;
    std::unordered_map<std::size_t, std::size_t> positions;
    std::vector<std::size_t> pending;
    auto enqueue = [&](std::size_t i) {
        if (positions.emplace(i, pending.size()).second) {
            pending.push_back(i);
            edges.emplace_back();
        }
    };
    enqueue(root);
    for (const auto child : index.dies[root].children) {
        if (child >= index.dies.size()) {
            result.invalid_tree = true;
            continue;
        }
        result.children.push_back(index.dies[child].offset);
        enqueue(child);
    }
    for (std::size_t pos = 0; pos < pending.size(); ++pos) {
        const auto& die = index.dies[pending[pos]];
        auto out = describe(die);
        for (const auto& a : die.attributes) {
            if (!reference_form(a.form) && !reference_attribute(a.name)) continue;
            auto r = resolve(index, offsets, die, a);
            const auto ref_index = out.references.size();
            out.references.push_back(std::move(r.reference));
            if (r.target != no_index && follow_reference(a.name)) {
                enqueue(r.target);
                edges[pos].push_back({positions.at(r.target), ref_index});
            }
        }
        result.dies.push_back(std::move(out));
    }

    // Iterative DFS marks back edges, including self references, without using
    // the C++ call stack for arbitrarily deep typedef or qualifier chains.
    struct Frame { std::size_t node; std::size_t next; };
    std::vector<unsigned char> color(result.dies.size(), 0);
    std::vector<Frame> stack;
    for (std::size_t start = 0; start < color.size(); ++start) {
        if (color[start]) continue;
        color[start] = 1;
        stack.push_back({start, 0});
        while (!stack.empty()) {
            auto& frame = stack.back();
            if (frame.next == edges[frame.node].size()) {
                color[frame.node] = 2;
                stack.pop_back();
                continue;
            }
            const auto edge = edges[frame.node][frame.next++];
            if (color[edge.target] == 1) {
                result.dies[frame.node].references[edge.reference].status =
                    DwarfScopeReferenceStatus::cycle;
            } else if (color[edge.target] == 0) {
                color[edge.target] = 1;
                stack.push_back({edge.target, 0});
            }
        }
    }
    for (const auto& die : result.dies)
        for (const auto& ref : die.references)
            if (ref.status != DwarfScopeReferenceStatus::resolved)
                result.unresolved.push_back({die.offset, ref});
    return result;
}

} // namespace cx::debug
