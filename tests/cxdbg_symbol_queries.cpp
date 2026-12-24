#include "cxdbg_symbol_fixture.hpp"
#include "../src/cxdbg_symbol_queries.hpp"
#include "../src/cxdbg_dwarf_die_index.hpp"
#include "../src/cxdbg_pdb_symbol_lookup.hpp"

#include <cassert>
#include <iostream>
#include <sstream>

using namespace cx;
using namespace cx::debug;
namespace {
void real_elf_sections_feed_owning_die_name_range_and_raw_offset_queries() {
    auto bytes=symbol_fixture::elf();
    const auto material=parse_debug_materials(bytes,path("owned"));
    bytes.clear();
    assert(material.dwarf_dies && material.dwarf_dies->dies.size()==2 && material.lines.size()==2);
    assert(material.dwarf_dies->dies[0].offset==11 && material.dwarf_dies->dies[1].offset==16);
    const auto query=debug_material_symbol_lookup(material,"demo");
    assert(query["ok"]==true && query["matches"].size()==1);
    const auto& symbol=query["matches"][0];
    assert(symbol["name"]=="demo" && symbol["offset"]==16 && symbol["parentOffset"]==11);
    assert(symbol["range"]["begin"]==0x401000 && symbol["range"]["end"]==0x401020);
    assert(debug_material_function_name(material,0x401008)=="demo");
    assert(!debug_material_function_name(material,0x401020));
    const auto die=debug_material_die_lookup(material,16);
    assert(die["matches"].size()==1 && die["matches"][0]["attributes"][3]["unsigned"]==1);
    assert(die["scope"]["status"]=="ok" && die["scope"]["parents"][0]["offset"]==11);
    assert(die["scope"]["offsetDomain"]==".debug_info");
    assert(debug_material_die_lookup(material,17)["matches"].empty());
    assert(debug_material_symbol_lookup(material,"de",true)["matches"].size()==1);
    const auto capped=debug_material_die_lookup(material,{},1);
    assert(capped["total"]==2 && capped["truncated"]==true && capped["matches"].size()==1);
    const auto unsupported=parse_debug_materials(symbol_fixture::elf(true),path("owned"));
    assert(!unsupported.dwarf_dies && unsupported.lines.size()==2);
    assert(debug_material_symbol_lookup(unsupported,"demo")["ok"]==false);
}
void real_pe_msf_dbi_tpi_and_module_records_reach_symbol_and_type_queries() {
    auto pdb=symbol_fixture::pdb();
    const auto material=parse_debug_materials(fixture::pe(),path("owned.exe"),pdb,path("selected.pdb"));
    pdb.clear();
    assert(material.pdb_lookup && material.pdb_lookup->type_count()==4 && material.lines.size()==2);
    const auto named=debug_material_symbol_lookup(material,"demo");
    assert(named["ok"]==true && named["matches"].size()==2);
    assert(named["matches"][0]["rva"]==0x1000 && named["matches"][0]["preferredVa"]==0x140001000ull);
    assert(debug_material_function_name(material,0x1008)=="demo");
    assert(!debug_material_function_name(material,0x1020));
    const auto pointer=debug_material_type_lookup(material,0x1000);
    assert(pointer["matches"][0]["pointer"]["type"]==0x74);
    const auto procedure=debug_material_type_lookup(material,0x1002);
    assert(procedure["matches"][0]["procedure"]["argumentList"]==0x1001);
    assert(debug_material_type_lookup(material,0x1003)["matches"][0]["layout"]=="unsupported-record");
    assert(debug_material_type_lookup(material,0x999)["matches"].empty());
    const auto no_pdb=parse_debug_materials(fixture::pe(),path("owned.exe"));
    assert(!no_pdb.pdb_lookup && debug_material_symbol_lookup(no_pdb,"demo")["ok"]==false);
    const auto report=debug_materials_json(material);
    assert(report["capabilities"]["pdbTypeRecordQueries"]==true &&
        report["capabilities"]["functionOrVariableTypes"]==false);
}
void function_entries_use_exact_names_and_module_addresses() {
    const auto elf=parse_debug_materials(symbol_fixture::elf(),path("owned"));
    assert(debug_material_function_entry(elf,"demo")==0x401000);
    assert(!debug_material_function_entry(elf,"de"));
    assert(!debug_material_function_entry(elf,""));
    const auto pdb_bytes=symbol_fixture::pdb();
    const auto pe=parse_debug_materials(fixture::pe(),path("owned.exe"),pdb_bytes,path("selected.pdb"));
    assert(debug_material_function_entry(pe,"demo")==0x1000);
    assert(!debug_material_function_entry(pe,"de"));
    DebugMaterials empty;
    assert(!debug_material_function_entry(empty,"demo"));
}
void function_entries_filter_dwarf_records_and_preserve_ambiguity() {
    auto index=std::make_shared<DwarfDieIndexResult>();
    DwarfDie die;
    die.tag=0x2e;
    DwarfDieAttribute name; name.name=0x03; name.has_string_value=true; name.string_value="demo";
    DwarfDieAttribute linkage=name; linkage.name=0x6e; linkage.string_value="_Z4demov";
    DwarfDieAttribute low; low.name=0x11; low.form=1; low.has_unsigned_value=true; low.unsigned_value=0x100;
    DwarfDieAttribute high; high.name=0x12; high.form=0x0f; high.has_unsigned_value=true; high.unsigned_value=0x20;
    die.attributes={name,linkage,low,high};
    index->dies.push_back(die);
    index->dies.push_back(die);
    auto declaration=die;
    DwarfDieAttribute flag; flag.name=0x3c; flag.form=0x19;
    declaration.attributes.push_back(flag);
    declaration.attributes[2].unsigned_value=0x200;
    index->dies.push_back(declaration);
    auto inlined=die; inlined.tag=0x1d; inlined.attributes[2].unsigned_value=0x300;
    index->dies.push_back(inlined);
    auto no_range=die; no_range.attributes.pop_back();
    index->dies.push_back(no_range);
    DebugMaterials material; material.dwarf_dies=index;
    assert(debug_material_function_entry(material,"demo")==0x100);
    assert(debug_material_function_entry(material,"_Z4demov")==0x100);
    assert(!debug_material_function_entry(material,"_Z4demo"));
    auto other=die; other.attributes[2].unsigned_value=0x400;
    index->dies.push_back(other);
    assert(!debug_material_function_entry(material,"demo"));
    assert(!debug_material_function_entry(material,"_Z4demov"));
}
Json cli(Options options) {
    std::ostringstream output;
    struct Capture {
        std::streambuf* previous;
        ~Capture() { std::cout.rdbuf(previous); }
    } capture{std::cout.rdbuf(output.rdbuf())};
    assert(symbols_command(options)==0);
    return Json::parse(output.str());
}
void normal_symbols_command_consumes_explicit_fixture_files() {
    fixture::Directory files;
    const auto program=files.write("owned.exe",fixture::pe());
    const auto symbols=files.write("selected.pdb",symbol_fixture::pdb());
    Options options; options.json=true; options.debug_directory=u8(files.root);
    options.debug_program=u8(program); options.debug_symbols=u8(symbols); options.debug_symbol="demo";
    assert(cli(options)["query"]["matches"].size()==2);
    options.debug_symbol.clear(); options.debug_type_index="0x1000";
    assert(cli(options)["query"]["matches"][0]["pointer"]["type"]==0x74);
    const auto elf=files.write("owned",symbol_fixture::elf());
    options.debug_program=u8(elf); options.debug_symbols.clear(); options.debug_type_index.clear();
    options.debug_die_offset="0x10";
    assert(cli(options)["query"]["matches"][0]["name"]=="demo");
}
}
int main() {
    real_elf_sections_feed_owning_die_name_range_and_raw_offset_queries();
    real_pe_msf_dbi_tpi_and_module_records_reach_symbol_and_type_queries();
    function_entries_use_exact_names_and_module_addresses();
    function_entries_filter_dwarf_records_and_preserve_ambiguity();
    normal_symbols_command_consumes_explicit_fixture_files();
}
