// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_scope_types.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <limits>
#include <string>

using namespace cx::debug;

namespace {
DwarfDieAttribute text(std::uint64_t name, std::string value) {
    DwarfDieAttribute a;
    a.name = name;
    a.form = 0x08; // DW_FORM_string
    a.string_value = std::move(value);
    a.has_string_value = true;
    return a;
}
DwarfDieAttribute value(std::uint64_t name, std::uint64_t form, std::uint64_t n) {
    DwarfDieAttribute a;
    a.name = name;
    a.form = form;
    a.unsigned_value = n;
    a.has_unsigned_value = true;
    return a;
}
std::size_t add(DwarfDieIndexResult& index, std::uint64_t offset,
                std::uint64_t tag, std::size_t parent, std::string name = {}) {
    DwarfDie die;
    die.offset = offset;
    die.tag = tag;
    die.unit_index = 0;
    die.parent_index = parent;
    if (!name.empty()) die.attributes.push_back(text(0x03, std::move(name)));
    const auto i = index.dies.size();
    index.dies.push_back(std::move(die));
    if (parent < i) index.dies[parent].children.push_back(i);
    return i;
}
DwarfDieIndexResult fixture() {
    DwarfDieIndexResult index;
    DwarfDieUnit unit;
    unit.offset = 0x100;
    unit.end_offset = 0x300;
    index.units.push_back(unit);
    const auto none = static_cast<std::size_t>(-1);
    const auto cu = add(index, 0x110, 0x11, none, "local.cpp");
    const auto ns = add(index, 0x120, 0x39, cu, "local");
    const auto structure = add(index, 0x130, 0x13, ns, "Record");
    const auto alias = add(index, 0x140, 0x16, ns, "RecordPtr");
    const auto ptr = add(index, 0x150, 0x0f, ns);
    const auto constant = add(index, 0x160, 0x26, ns);
    const auto fn = add(index, 0x170, 0x2e, ns, "inspect");
    const auto param = add(index, 0x180, 0x05, fn, "record");
    add(index, 0x190, 0x0d, structure, "count");
    index.dies[alias].attributes.push_back(value(0x49, 0x13, 0x50));
    index.dies[ptr].attributes.push_back(value(0x49, 0x11, 0x60));
    index.dies[constant].attributes.push_back(value(0x49, 0x15, 0x30));
    index.dies[fn].attributes.push_back(value(0x49, 0x10, 0x140));
    index.dies[fn].attributes.push_back(value(0x3a, 0x0f, 2));
    index.dies[fn].attributes.push_back(value(0x3b, 0x0f, 42));
    index.dies[fn].attributes.push_back(value(0x39, 0x0b, 7));
    index.dies[fn].attributes.push_back(value(0x3c, 0x0c, 1));
    index.dies[param].attributes.push_back(value(0x49, 0x12, 0x40));
    return index;
}
const DwarfScopeDie& find_die(const DwarfScopeTypesResult& result, std::uint64_t offset) {
    const auto it = std::find_if(result.dies.begin(), result.dies.end(),
        [offset](const auto& die) { return die.offset == offset; });
    assert(it != result.dies.end());
    return *it;
}
void scope_and_types() {
    auto index = fixture();
    const auto result = describe_dwarf_scope_types(index, 0x170);
    assert(result);
    assert(!result.invalid_tree);
    assert(result.parents.size() == 2);
    assert(result.parents[0].name == "local.cpp");
    assert(result.parents[1].name == "local");
    assert(result.children.size() == 1 && result.children[0] == 0x180);
    const auto& fn = find_die(result, 0x170);
    assert(fn.tag == 0x2e && fn.name == "inspect");
    assert(fn.source.file == 2 && fn.source.line == 42 && fn.source.column == 7);
    assert(fn.source.declaration == true);
    assert(fn.references[0].target_offset == 0x140);
    const auto& param = find_die(result, 0x180);
    assert(param.tag == 0x05 && param.name == "record");
    assert(!param.source.line && !param.source.declaration);
    assert(find_die(result, 0x140).tag == 0x16);
    assert(find_die(result, 0x140).references[0].target_offset == 0x150);
    assert(find_die(result, 0x150).tag == 0x0f);
    assert(find_die(result, 0x150).references[0].target_offset == 0x160);
    assert(find_die(result, 0x160).tag == 0x26);
    assert(find_die(result, 0x160).references[0].target_offset == 0x130);
    assert(find_die(result, 0x130).tag == 0x13);
    assert(result.unresolved.empty());
    index.dies.clear();
    assert(fn.name == "inspect" && result.parents[1].name == "local");
}
void unresolved_and_cycles() {
    auto index = fixture();
    index.dies[5].attributes[0] = value(0x49, 0x13, 0x40); // const -> typedef
    index.dies[6].attributes.push_back(value(0x47, 0x20, 123));
    index.dies[6].attributes.push_back(value(0x31, 0x10, 0x2f0));
    index.dies[6].attributes.push_back(value(0x1d, 0x15,
        std::numeric_limits<std::uint64_t>::max()));
    const auto result = describe_dwarf_scope_types(index, 0x170);
    assert(result);
    bool cycle = false, unsupported = false, missing = false, overflow = false;
    for (const auto& issue : result.unresolved) {
        switch (issue.reference.status) {
        case DwarfScopeReferenceStatus::cycle: cycle = true; break;
        case DwarfScopeReferenceStatus::unsupported_form: unsupported = true; break;
        case DwarfScopeReferenceStatus::target_not_found: missing = true; break;
        case DwarfScopeReferenceStatus::offset_overflow: overflow = true; break;
        default: break;
        }
    }
    assert(cycle && unsupported && missing && overflow);
}
void ambiguity_and_units() {
    auto index = fixture();
    const auto none = static_cast<std::size_t>(-1);
    add(index, 0x140, 0x24, none, "duplicate");
    assert(describe_dwarf_scope_types(index, 0x140).status == DwarfScopeQueryStatus::ambiguous_offset);
    auto result = describe_dwarf_scope_types(index, 0x170);
    assert(find_die(result, 0x170).references[0].status == DwarfScopeReferenceStatus::ambiguous_target);
    assert(find_die(result, 0x180).references[0].status == DwarfScopeReferenceStatus::ambiguous_target);

    index = fixture();
    DwarfDieUnit second;
    second.offset = 0x300;
    second.end_offset = 0x400;
    index.units.push_back(second);
    const auto other = add(index, 0x310, 0x24, none, "int");
    index.dies[other].unit_index = 1;
    index.dies[6].attributes[1] = value(0x49, 0x10, 0x310);
    result = describe_dwarf_scope_types(index, 0x170);
    assert(find_die(result, 0x310).name == "int");
    index.dies[6].attributes[1] = value(0x49, 0x13, 0x210);
    result = describe_dwarf_scope_types(index, 0x170);
    assert(find_die(result, 0x170).references[0].status == DwarfScopeReferenceStatus::target_not_found);
}
void malformed_and_missing() {
    auto index = fixture();
    assert(describe_dwarf_scope_types(index, 0x999).status == DwarfScopeQueryStatus::offset_not_found);
    index.dies[1].parent_index = 6;
    index.dies[6].children.push_back(999);
    const auto result = describe_dwarf_scope_types(index, 0x170);
    assert(result && result.invalid_tree);
    index.error = DwarfDieErrorCode::truncated_input;
    assert(describe_dwarf_scope_types(index, 0x170).status == DwarfScopeQueryStatus::invalid_index);

    index = fixture();
    index.dies[6].unit_index = 99;
    index.dies[6].attributes.push_back(value(0x31, 0x11, 0x30));
    DwarfDieAttribute absent;
    absent.name = 0x47;
    absent.form = 0x10;
    index.dies[6].attributes.push_back(absent);
    const auto refs = describe_dwarf_scope_types(index, 0x170);
    const auto& fn = find_die(refs, 0x170);
    assert(fn.references[1].status == DwarfScopeReferenceStatus::invalid_unit);
    assert(fn.references[2].status == DwarfScopeReferenceStatus::missing_value);
}
} // namespace

int main() {
    scope_and_types();
    unresolved_and_cycles();
    ambiguity_and_units();
    malformed_and_missing();
}
