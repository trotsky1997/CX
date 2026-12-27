// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_materials.hpp"
#include "cxdbg_source_breakpoint_plan.hpp"
#include "cxdbg_symbol_queries.hpp"
#include <iostream>

namespace cx::debug {
int symbols_command(const Options& options) {
    if (options.debug_program.empty()) fail("debug_symbols", "cx debug symbols requires an explicit --program");
    if (!options.passthrough.empty()) fail("debug_symbols", "offline symbols does not launch a program or accept program arguments");
    if (options.debug_source.empty() != (options.debug_line == 0))
        fail("debug_symbols", "--source and a positive --line must be supplied together");
    if (options.debug_column && (options.debug_source.empty() || !options.debug_line))
        fail("debug_symbols", "--column requires --source and --line");
    if (!options.debug_offset.empty() && !options.debug_source.empty())
        fail("debug_symbols", "choose source/line lookup or --offset");
    if(!options.debug_dwarf_table.empty() && (!options.debug_dwarf_ranges.empty()||options.debug_offset.empty()||!options.debug_source.empty()))
        fail("debug_symbols","DWARF table query requires --offset base and one query mode");
    if (!options.debug_dwarf_ranges.empty() && (options.debug_offset.empty() || !options.debug_source.empty()))
        fail("debug_symbols", "--dwarf-ranges requires an explicit list --offset and no source query");
    if (options.debug_source.find('\0') != string::npos)
        fail("debug_symbols", "recorded source identity cannot contain NUL");
    const auto query_count=unsigned(!options.debug_symbol.empty())+unsigned(!options.debug_symbol_prefix.empty())+
        unsigned(!options.debug_type_index.empty())+unsigned(!options.debug_die_offset.empty());
    if(query_count>1 || (query_count && (!options.debug_source.empty() || !options.debug_offset.empty() ||
        !options.debug_dwarf_table.empty() || !options.debug_dwarf_ranges.empty())))
        fail("debug_symbols","choose one symbol, type-index, DIE-offset, line or address query");
    const auto root = options.debug_directory.empty() ? fs::current_path() : fs::absolute(path(options.debug_directory));
    const auto material = load_debug_materials(root, path(options.debug_program), options.debug_symbols.empty()
        ? std::nullopt : std::optional<Path>(path(options.debug_symbols)));
    auto report = debug_materials_json(material);
    bool matched = true;
    if(!options.debug_symbol.empty() || !options.debug_symbol_prefix.empty()) {
        report["query"]=debug_material_symbol_lookup(material,
            options.debug_symbol.empty()?options.debug_symbol_prefix:options.debug_symbol,!options.debug_symbol_prefix.empty());
        matched=report["query"].value("ok",false) && !report["query"]["matches"].empty();
    } else if(!options.debug_type_index.empty()) {
        const auto index=debug_material_offset(options.debug_type_index);
        if(!index || *index>UINT32_MAX) fail("debug_symbols","--type-index requires an unsigned 32-bit decimal or 0x index");
        report["query"]=debug_material_type_lookup(material,static_cast<std::uint32_t>(*index));
        matched=report["query"].value("ok",false) && !report["query"]["matches"].empty();
    } else if(!options.debug_die_offset.empty()) {
        const auto offset=debug_material_offset(options.debug_die_offset);
        if(!offset) fail("debug_symbols","--die-offset requires an unsigned decimal or 0x .debug_info offset");
        report["query"]=debug_material_die_lookup(material,*offset);
        matched=report["query"].value("ok",false) && !report["query"]["matches"].empty();
    } else if(!options.debug_dwarf_table.empty()){
        auto base=debug_material_offset(options.debug_offset);
        if(!base)fail("debug_symbols","DWARF contribution base must be unsigned");
        report["query"]=load_debug_dwarf_index(root,path(options.debug_program),options.debug_dwarf_table,*base,options.debug_dwarf_index);
        matched=report["query"].value("ok",false);
    }else if (!options.debug_dwarf_ranges.empty()) {
        const auto offset = debug_material_offset(options.debug_offset);
        if (!offset) fail("debug_symbols", "DWARF range list --offset must be unsigned");
        report["query"] = load_debug_dwarf_ranges(root,path(options.debug_program),
            options.debug_dwarf_ranges,*offset,options.debug_range_base);
        matched = report["query"].value("ok",false);
    } else if (!options.debug_source.empty()) {
        report["query"] = debug_material_line_lookup(material, options.debug_source, options.debug_line,
            options.debug_column ? std::optional<std::uint32_t>(options.debug_column) : std::nullopt);
        matched = !report["query"]["matches"].empty();
        LineTable lines;
        for(const auto& row:material.lines)if(row.column)
            lines.add({u8(material.program),row.offset,row.length,row.source,row.line,*row.column,{}});
        const auto plan=plan_source_breakpoint(lines,options.debug_source,options.debug_line,false);
        Json candidates=Json::array();
        for(const auto& location:plan.locations)candidates.push_back({{"source",location.source_path},{"line",location.line},{"column",location.column},{"offset",location.section_offset}});
        report["query"]["nearestBreakpointLocations"]=Json{{"line",plan.selected_line},{"ambiguous",plan.ambiguous},{"locations",candidates}};
    } else if (!options.debug_offset.empty()) {
        const auto offset = debug_material_offset(options.debug_offset);
        if (!offset) fail("debug_symbols", "--offset requires an unsigned decimal or 0x hexadecimal address in the reported address space");
        report["query"] = debug_material_offset_lookup(material, *offset);
        report["query"]["symbolLookup"]=debug_material_symbol_offset_lookup(material,*offset);
        matched = !report["query"]["matches"].empty() || !report["query"]["symbolLookup"]["matches"].empty();
    }
    if (options.json) std::cout << report.dump(2) << '\n';
    else {
        std::cout << "CXDBG local symbols: " << material.status << "\nProgram: " << u8(material.program)
             << "\nAddress space: " << material.address_kind << "\nSource ranges: " << material.lines.size() << '\n';
        for (const auto& source : report["sources"])
            std::cout << "  " << source["adapterData"]["recordedPath"].get<string>() << '\n';
        if (report.contains("query")) {
            for (const auto& line : report["query"]["matches"]) {
                if (report["query"].value("kind",string{})=="dwarf-ranges")
                    std::cout << "  " << line["begin"].dump() << " .. " << line["end"].dump() << '\n';
                else if(report["query"].value("kind",string{})=="dwarf-index" ||
                        report["query"].value("kind",string{})=="symbol-name" ||
                        report["query"].value("kind",string{})=="pdb-type" ||
                        report["query"].value("kind",string{})=="dwarf-die")std::cout<<"  "<<line.dump()<<'\n';
                else std::cout << "  " << line["source"].get<string>() << ':' << line["line"].dump() << " -> " << line["offset"].dump()
                          << " + " << line["length"].dump() << " (" << material.address_kind << ")\n";
            }
            if(report["query"].contains("symbolLookup"))
                for(const auto& symbol:report["query"]["symbolLookup"]["matches"]) std::cout<<"  "<<symbol.dump()<<'\n';
            if (report["query"].contains("unavailableReason")) std::cout << "  " << report["query"]["unavailableReason"].get<string>() << '\n';
        }
        if (material.metadata.contains("exports")) std::cout << "PE exports: " << material.metadata["exports"].size() << '\n';
        for (const auto& problem : material.issues)
            std::cout << "  " << problem["code"].get<string>() << ": " << problem["reason"].get<string>() << '\n';
    }
    return material.parsed && matched ? 0 : 1;
}
} // namespace cx::debug
