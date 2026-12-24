// SPDX-License-Identifier: Apache-2.0
// Source-only aggregate units. Fixtures are bytes, not generated executables.
#include "cxdbg_material_fixture.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;
using namespace cx::debug;
namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void dwarf_ranges() {
    const auto bytes=fixture::elf();
    const auto material=parse_debug_materials(bytes,path("owned-program"));
    require(material.parsed && material.lines.size()==2 && material.address_kind=="elf-link-time-virtual-address", "actual ELF/DWARF chain must retain its address space");
    require(material.lines[0].offset==0x401000 && material.lines[0].length==8 && !material.lines[0].column,
        "DWARF ranges and unknown columns must come from the actual line program");
    require(debug_material_line_lookup(material,"main.cpp",1)["matches"][0]["offset"]==0x401000,
        "source line must reach the real DWARF range");
    require(debug_material_line_lookup(material,"main.cpp",1,1)["matches"].empty(), "unknown column is not fabricated as column one");
    require(debug_material_offset_lookup(material,0x401007)["matches"][0]["line"]==1 &&
        debug_material_offset_lookup(material,0x401008)["matches"][0]["line"]==5 &&
        debug_material_offset_lookup(material,0x401010)["matches"].empty(), "offset ranges are half-open");
    const auto known=parse_debug_materials(fixture::elf(2,7),path("owned-program"));
    require(debug_material_line_lookup(known,"main.cpp",1,7)["matches"].size()==1, "explicit DWARF column remains queryable");
    const auto unsupported=parse_debug_materials(fixture::elf(5),path("owned-program"));
    require(unsupported.parsed && unsupported.status=="unsupported" && unsupported.lines.empty() && !unsupported.issues.empty(),
        "unsupported DWARF is reported without pretending the line program was decoded");
}
void explicit_pdb_chain() {
    const auto program=fixture::pe(), symbols=fixture::pdb();
    const auto metadata=parse_debug_materials(program,path("owned.exe"));
    require(metadata.parsed && metadata.lines.empty() && metadata.metadata["recordedPdb"]["opened"]==false,
        "embedded PDB path is retained as metadata without consumption");
    const auto material=parse_debug_materials(program,path("owned.exe"),symbols,path("explicit.pdb"));
    require(material.parsed && material.lines.size()==2 && material.address_kind=="pe-rva", "PE, MSF, DBI, C13 and section mapping must connect");
    require(material.lines[0].offset==0x1000 && material.lines[1].offset==0x1008 && !material.lines[0].column,
        "PE section-relative lines become RVA without an invented column or runtime base");
    require(debug_material_line_lookup(material,"main.cpp",10)["matches"][0]["offset"]==0x1000,
        "explicit PDB line query must use the mapped native records");
    const auto broken=parse_debug_materials(program,path("owned.exe"),std::span<const std::byte>{},path("broken.pdb"));
    require(broken.parsed && broken.lines.empty() && !broken.issues.empty(), "missing DBI retains PE metadata and an actionable reason");
    require(!debug_material_offset("-1") && !debug_material_offset("0x") && !debug_material_offset("18446744073709551616") &&
        debug_material_offset("0x1008")==0x1008 && debug_material_offset("4104")==0x1008,
        "offset input is an unsigned decimal/hex address, not a process memory reference");
}
void selected_local_files() {
    fixture::Directory files;
    const auto embedded=files.write("embedded.pdb",fixture::pdb());
    const auto program=files.write("owned.exe",fixture::pe(u8(embedded)));
    const auto no_symbols=load_debug_materials(files.root,program);
    require(no_symbols.lines.empty() && no_symbols.metadata["recordedPdb"]["opened"]==false,
        "even an existing embedded PDB is never automatically opened");
    const string source="\\\\unopened-host\\share\\source.cpp";
    const auto explicit_symbols=files.write("selected.pdb",fixture::pdb(source));
    const auto material=load_debug_materials(files.root,program,explicit_symbols);
    const auto loaded=debug_material_sources(material);
    require(material.lines.size()==2 && loaded.size()==1 && !loaded[0].contains("path") &&
        loaded[0]["adapterData"]["recordedPath"]==source, "recorded source paths are data, not implicit source-read requests");
    require(debug_material_line_lookup(material,"//unopened-host/share/source.cpp",10)["matches"].size()==1,
        "source slash spelling can be matched without accessing the path");
    const auto missing=load_debug_materials(files.root,program,files.root/"missing.pdb");
    require(missing.parsed && missing.lines.empty() && !missing.issues.empty(), "explicit missing symbol file does not erase program metadata");
    const auto outside=load_debug_materials(files.root,files.root.parent_path()/"outside-program");
    require(!outside.parsed && outside.issues[0]["code"]=="outside_workspace", "offline file reads stay inside the selected project root");
}
}
int main() {
    try { dwarf_ranges(); explicit_pdb_chain(); selected_local_files(); return 0; }
    catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
