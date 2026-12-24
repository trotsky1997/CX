// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pdb_symbol_lookup.hpp"

#include <cassert>
#include <limits>
#include <utility>

using namespace cx::debug;
using namespace cx::debug::pdb;

namespace {
Symbol make_symbol(std::string name, std::uint16_t section, std::uint32_t offset,
                   std::optional<std::uint32_t> length = {}) {
    Symbol s;
    s.name = std::move(name);
    s.section = section;
    s.offset = offset;
    s.length = length;
    if (length) s.kind = SymbolKind::global_proc32;
    return s;
}

TpiStream make_types() {
    TpiStream t;
    t.records.push_back({0x1002, 0x7777, UnknownRecord{0x7777, {std::byte{0x77}}}});
    t.records.push_back({0x1000, 0x1002, PointerRecord{0x74, 0}});
    t.records.push_back({0x1001, 0x1001, ModifierRecord{0x74, 1}});
    t.records.push_back({0x1003, 0x1201, ArgListRecord{{0x74, 0x75}}});
    t.records.push_back({0x1004, 0x1008, ProcedureRecord{0x74, 0, 0, 2, 0x1003}});
    return t;
}

PeAddressSectionTable make_sections() {
    PeAddressSectionTable table;
    table.image_base = 0x140000000ull;
    table.sections.push_back({".text", 0x1000, 0x200, 0x100, 0x400});
    table.sections.push_back({".data", 0x2000, 0x100, 0x100, 0x600});
    return table;
}

void test_queries() {
    SymbolResult symbols;
    symbols.symbols.push_back(make_symbol("alpha", 1, 0x20, 0x20));
    symbols.symbols.push_back(make_symbol("alpha", 2, 0x10));
    symbols.symbols.push_back(make_symbol("alphabet", 1, 0x30));
    symbols.symbols.push_back(make_symbol("Beta", 1, 0x10));
    symbols.symbols.push_back(make_symbol("outside", 3, 0x10));
    symbols.unsupported.push_back({0x7777, 7, {}, {}});
    auto built = build_symbol_lookup(std::move(symbols), make_types(), make_sections());
    assert(built);
    auto lookup = std::move(*built.lookup);
    assert(lookup.symbol_count() == 5 && lookup.type_count() == 5);
    assert(lookup.unsupported_symbols().size() == 1);
    auto exact = lookup.exact("alpha");
    assert(exact.size() == 2 && exact[0].symbol.section == 1 && exact[1].symbol.section == 2);
    assert(exact[0].rva == 0x1020 && exact[0].preferred_va == 0x140001020ull);
    auto prefix = lookup.prefix("alpha");
    assert(prefix.size() == 3 && prefix[2].symbol.name == "alphabet");
    assert(lookup.prefix("").size() == 5);
    assert(lookup.exact("ALPHA").empty());
    assert(lookup.at_section(1, 0x1f).empty());
    assert(lookup.at_section(1, 0x20).size() == 1);
    assert(lookup.at_section(1, 0x30).size() == 2);
    assert(lookup.at_section(1, 0x3f).size() == 1);
    assert(lookup.at_section(1, 0x40).empty());
    assert(lookup.at_section(0, 0).empty());
    assert(lookup.at_section(2, 0x11).empty());
    assert(lookup.at_rva(0x1030).size() == 2);
    assert(lookup.at_preferred_va(0x140001030ull).size() == 2);
    assert(lookup.at_preferred_va(0).empty());
    assert(lookup.at_preferred_va(std::numeric_limits<std::uint64_t>::max()).empty());
    assert(!lookup.exact("outside")[0].rva);
    assert(lookup.type(0x1000)->layout == TypeLayout::supported);
    assert(std::get<PointerRecord>(lookup.type(0x1000)->record.value).type == 0x74);
    assert(lookup.type(0x1002)->layout == TypeLayout::unsupported);
    assert(std::get<UnknownRecord>(lookup.type(0x1002)->record.value).raw.size() == 1);
    assert(!lookup.type(0x999));
    exact[0].symbol.name = "changed";
    assert(lookup.exact("alpha").size() == 2);
}

void test_failures() {
    SymbolResult broken;
    broken.error = SymbolError::truncated;
    broken.message = "truncated";
    auto failed = build_symbol_lookup(std::move(broken), make_types());
    assert(!failed && failed.error == LookupError::symbols && failed.symbol_error);
    auto bad_tpi = build_symbol_lookup({}, TpiError{TpiErrorCode::invalid_record, 56, "bad"});
    assert(!bad_tpi && bad_tpi.error == LookupError::tpi && bad_tpi.tpi_error->offset == 56);
    auto duplicate = make_types();
    duplicate.records.push_back(duplicate.records.front());
    auto dup = build_symbol_lookup({}, std::move(duplicate));
    assert(!dup && dup.error == LookupError::invalid_types);
    LookupLimits limits;
    limits.max_types = 2;
    auto limited = build_symbol_lookup({}, make_types(), {}, limits);
    assert(!limited && limited.error == LookupError::limit_exceeded);
    SymbolResult symbols;
    symbols.symbols.push_back(make_symbol("long", 1, 0));
    limits = {};
    limits.symbols.max_name_bytes = 3;
    auto name_limit = build_symbol_lookup(std::move(symbols), make_types(), {}, limits);
    assert(!name_limit && name_limit.error == LookupError::limit_exceeded);
    auto empty = read_symbol_lookup({});
    assert(!empty && empty.error == LookupError::symbols);
}

void test_address_overflow() {
    SymbolResult symbols;
    symbols.symbols.push_back(make_symbol("overflow", 1, 0x10));
    auto sections = make_sections();
    sections.image_base = std::numeric_limits<std::uint64_t>::max() - 1;
    auto built = build_symbol_lookup(std::move(symbols), TpiStream{}, sections);
    assert(built);
    auto entry = built.lookup->exact("overflow").front();
    assert(entry.rva == 0x1010 && !entry.preferred_va);
    assert(built.lookup->at_preferred_va(0).empty());
    sections.sections[0].virtual_address = std::numeric_limits<std::uint32_t>::max();
    SymbolResult other;
    other.symbols.push_back(make_symbol("overflow", 1, 0x10));
    auto no_rva = build_symbol_lookup(std::move(other), TpiStream{}, sections);
    assert(no_rva && !no_rva.lookup->exact("overflow").front().rva);
}
}

int main() {
    test_queries();
    test_failures();
    test_address_overflow();
}
