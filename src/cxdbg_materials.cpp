// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_materials.hpp"
#include "cxdbg_elf_sections.hpp"
#include "cxdbg_dwarf_lines.hpp"
#include "cxdbg_dwarf_ranges.hpp"
#include "cxdbg_dwarf_abbrev.hpp"
#include "cxdbg_dwarf_die_index.hpp"
#include "cxdbg_pdb_symbol_lookup.hpp"
#include "cxdbg_dwarf_address_table.hpp"
#include "cxdbg_dwarf_string_offsets.hpp"
#include "cxdbg_pdb_public_symbols.hpp"
#include "cxdbg_pdb_type_records.hpp"
#include "cxdbg_pe_section_address.hpp"
#include "cxdbg_source_breakpoint_plan.hpp"
#include "cxdbg_pe_exports.hpp"
#include "cxdbg_pdb_msf.hpp"
#include "cxdbg_pdb_dbi.hpp"
#include "cxdbg_pe_debug.hpp"
#include "cxdbg_codeview_lines.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <map>
#include <system_error>
#include <tuple>
#include <variant>

namespace cx::debug {
namespace {
using Bytes = std::span<const std::byte>;
constexpr std::size_t max_artifact_bytes = 256u * 1024u * 1024u;
constexpr std::size_t max_material_lines = 1000000;
void issue(DebugMaterials& out, const string& code, const string& reason,
           const string& context = {}, std::optional<std::uint64_t> offset = {},
           const string& domain = {}) {
    Json value = {{"code", code}, {"reason", reason}};
    if (!context.empty()) value["context"] = context;
    if (offset) { value["offset"] = *offset; value["offsetDomain"] = domain; }
    out.issues.push_back(std::move(value));
}
std::uint16_t little16(Bytes bytes, std::size_t at) {
    return std::uint16_t(std::to_integer<unsigned char>(bytes[at])) |
        (std::uint16_t(std::to_integer<unsigned char>(bytes[at+1])) << 8);
}
std::vector<std::uint8_t> octets(Bytes bytes) {
    std::vector<std::uint8_t> result;
    result.reserve(bytes.size());
    for (auto byte : bytes) result.push_back(std::to_integer<std::uint8_t>(byte));
    return result;
}
string source_key(string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}
string source_name(const string& value) {
    const auto at = value.find_last_of("/\\");
    return at == string::npos ? value : value.substr(at+1);
}
Json line_json(const MaterialLine& value) {
    return {{"offset", value.offset}, {"length", value.length}, {"source", value.source},
        {"line", value.line}, {"column", value.column ? Json(*value.column) : Json(nullptr)}, {"unit", value.unit}};
}
bool local(const Path& value) {
    const auto text = u8(value);
    return !text.empty() && !text.starts_with("//") && !text.starts_with("\\\\") &&
        text.find('\0') == string::npos && text.find("://") == string::npos;
}
bool within(const Path& value, const Path& root) {
    auto part = value.begin();
    for (const auto& expected : root) {
        if (part == value.end() || *part != expected) return false;
        ++part;
    }
    return true;
}
std::optional<Path> selected_file(DebugMaterials& out, const Path& root, const Path& value, const char* kind) {
    if (!local(value)) { issue(out, "local_path_required", string(kind)+" must be an explicit local path"); return {}; }
    std::error_code error;
    auto result = fs::weakly_canonical(value.is_absolute() ? value : root/value, error);
    if (error || !within(result, root)) { issue(out, "outside_workspace", string(kind)+" must resolve inside the explicit workspace root"); return {}; }
    if (!fs::is_regular_file(result, error) || error) {
        issue(out, "missing_material", string(kind)+" must name an existing regular file", u8(result)); return {};
    }
    return result;
}
std::optional<std::vector<std::byte>> read_selected(DebugMaterials& out, const Path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) { issue(out, "read_failed", "Cannot open the explicitly selected material", u8(file)); return {}; }
    std::vector<std::byte> bytes;
    std::array<char, 16384> chunk;
    while (input) {
        input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > max_artifact_bytes - bytes.size()) {
            issue(out, "material_limit", "Selected material exceeds the 256 MiB input limit", u8(file)); return {};
        }
        const auto first = reinterpret_cast<const std::byte*>(chunk.data());
        bytes.insert(bytes.end(), first, first+count);
    }
    if (!input.eof()) { issue(out, "read_failed", "Cannot finish reading the selected material", u8(file)); return {}; }
    return bytes;
}
const char* machine_name(PeArchitecture value) {
    switch (value) {
    case PeArchitecture::x86: return "x86";
    case PeArchitecture::x64: return "x64";
    case PeArchitecture::arm: return "arm";
    case PeArchitecture::arm64: return "arm64";
    default: return "unknown";
    }
}
const char* msf_reason(MsfErrorCode value) {
    switch (value) {
    case MsfErrorCode::truncated: return "PDB MSF data is truncated";
    case MsfErrorCode::bad_signature: return "Explicit symbols are not an MSF 7.00 PDB";
    case MsfErrorCode::invalid_superblock: return "PDB MSF superblock is unsupported or malformed";
    case MsfErrorCode::limit_exceeded: return "PDB MSF material exceeds the reader limit";
    case MsfErrorCode::invalid_block: return "PDB MSF references an unavailable block";
    case MsfErrorCode::invalid_directory: return "PDB MSF stream directory is malformed";
    case MsfErrorCode::stream_out_of_range: return "Selected PDB stream index is outside its directory";
    case MsfErrorCode::absent_stream: return "Selected PDB stream is explicitly absent";
    }
    return "PDB MSF stream is unavailable";
}
void finish(DebugMaterials& out) {
    if (!out.lines.empty()) out.status = out.issues.empty() ? "available" : "partial";
    else if (out.parsed && out.status == "unavailable") out.status = "metadata-only";
    std::sort(out.lines.begin(), out.lines.end(), [](const MaterialLine& a, const MaterialLine& b) {
        return std::tie(a.offset,a.source,a.line,a.unit) < std::tie(b.offset,b.source,b.line,b.unit);
    });
}
void parse_elf(DebugMaterials& out, Bytes bytes) {
    out.format = "elf"; out.address_kind = "elf-link-time-virtual-address";
    out.metadata["parserScope"] = "ELF64 little-endian; uncompressed DWARF32 line programs v2-v5 and common non-indexed DIE forms v2-v5; no relocation processing";
    ElfError error;
    const auto sections = ElfSections::parse(bytes, error);
    if (!sections) { issue(out, "elf_sections_unavailable", error.message ? error.message : "ELF sections are unavailable", {}, error.offset, "program-file"); return; }
    out.parsed = true;
    const auto type = little16(bytes, 16);
    out.metadata["elfType"] = type;
    out.metadata["machine"] = little16(bytes, 18);
    if (type != 2 && type != 3) {
        out.status = "unsupported";
        issue(out, "elf_relocations_unsupported", "Line addresses require an executable/shared image; relocatable ELF input needs unsupported relocations"); return;
    }
    if (const auto text = sections->text()) out.metadata["text"] = {{"address", text->address}, {"size", text->size}};
    if(const auto info=sections->debug_info()) {
        if(const auto abbrev=sections->debug_abbrev()) {
            const auto strings=sections->debug_str();
            const auto line_strings=sections->debug_line_str();
            auto parsed=parse_dwarf_die_index(octets(info->bytes),octets(abbrev->bytes),
                strings?octets(strings->bytes):std::vector<std::uint8_t>{},
                4096, 1000000, 4000000, 1048576, 1048576, 16777216,
                line_strings?octets(line_strings->bytes):std::vector<std::uint8_t>{});
            if(parsed) {
                out.metadata["dwarfDieIndex"]={{"units",parsed.units.size()},{"dies",parsed.dies.size()},
                    {"offsetDomain",".debug_info"},{"indexedForms",false}};
                out.dwarf_dies=std::make_shared<const DwarfDieIndexResult>(std::move(parsed));
            } else issue(out,"dwarf_die_index_unavailable",parsed.message,".debug_info");
        } else issue(out,"dwarf_die_abbrev_missing","DIE indexing requires the selected .debug_abbrev section",".debug_info");
    }
    if (const auto range = sections->debug_ranges()) out.metadata["debugRanges"]={{"section",".debug_ranges"},{"size",range->size}};
    if (const auto range = sections->debug_rnglists()) out.metadata["debugRnglists"]={{"section",".debug_rnglists"},{"size",range->size}};
    if(const auto abbreviations=sections->debug_abbrev()){
        auto parsed=parse_dwarf_abbrev(octets(abbreviations->bytes));
        if(parsed){
            Json tables=Json::array();
            for(const auto& table:parsed.tables){
                Json entries=Json::array();
                for(const auto& item:table.entries){
                    if(entries.size()>=4096)break;
                    Json attrs=Json::array();
                    for(const auto& attribute:item.attributes){
                        Json row{{"name",attribute.name},{"form",attribute.form}};
                        if(attribute.has_implicit_const)row["implicitConst"]=attribute.implicit_const;
                        attrs.push_back(std::move(row));
                    }
                    entries.push_back({{"code",item.code},{"tag",item.tag},{"children",item.has_children},{"attributes",attrs}});
                }
                tables.push_back({{"offset",table.offset},{"entries",entries},{"count",table.entries.size()}});
            }
            out.metadata["dwarfAbbreviations"]=std::move(tables);
        }else issue(out,"dwarf_abbrev_unavailable",parsed.message,".debug_abbrev");
    }
    if(const auto offsets=sections->debug_str_offsets()){
        Json contributions=Json::array();
        for(std::uint64_t offset=0;offset<offsets->size&&contributions.size()<4096;){
            auto parsed=parse_dwarf_string_offsets_contribution(offsets->bytes,offset,DwarfStringOffsetsEndian::little);
            if(!parsed){issue(out,"dwarf_str_offsets_unavailable",parsed.message,".debug_str_offsets");break;}
            const auto& c=parsed.contribution;
            contributions.push_back({{"headerOffset",c.header_offset},{"base",c.entries_offset},{"count",c.entry_count},{"offsetSize",c.offset_size}});
            offset=c.end_offset;
        }
        out.metadata["dwarfStringOffsets"]=std::move(contributions);
    }
    if(const auto addresses=sections->debug_addr()){
        Json contributions=Json::array();auto data=octets(addresses->bytes);
        for(std::size_t offset=0;offset<data.size()&&contributions.size()<4096;){
            auto parsed=parse_dwarf_address_table(data,offset,DwarfAddressTableEndian::little);
            if(!parsed){issue(out,"dwarf_address_table_unavailable",parsed.message,".debug_addr");break;}
            contributions.push_back({{"headerOffset",offset},{"base",parsed.contribution_base},{"count",parsed.entry_count},{"addressSize",parsed.address_size}});
            offset=static_cast<std::size_t>(parsed.end_offset);
        }
        out.metadata["dwarfAddressTables"]=std::move(contributions);
    }
    const auto section = sections->debug_line();
    if (!section) { issue(out, "missing_debug_line", "The explicit ELF image has no .debug_line section"); return; }

    const auto strings_view = [](const std::optional<ElfSection>& strings) -> std::span<const std::uint8_t> {
        if (!strings) return {};
        return {reinterpret_cast<const std::uint8_t*>(strings->bytes.data()), strings->bytes.size()};
    };
    const auto lines = parse_dwarf_line(octets(section->bytes), 8, 4096, max_material_lines,
                                        strings_view(sections->debug_line_str()), strings_view(sections->debug_str()));
    if (!lines) {
        if (lines.error == DwarfLineErrorCode::unsupported_version) out.status = "unsupported";
        issue(out, "dwarf_lines_unavailable", lines.message, ".debug_line"); return;
    }
    std::map<std::uint64_t, string> compilation_directories;
    if (out.dwarf_dies) {
        for (const auto& die : out.dwarf_dies->dies) {
            if (die.tag != 0x11) continue; // DW_TAG_compile_unit
            const DwarfDieAttribute* line_table = nullptr;
            const DwarfDieAttribute* directory = nullptr;
            for (const auto& attribute : die.attributes) {
                if (attribute.name == 0x10 && attribute.has_unsigned_value) line_table = &attribute;
                if (attribute.name == 0x1b && attribute.has_string_value) directory = &attribute;
            }
            if (!line_table || !directory || !directory->string_value.starts_with('/')) continue;
            const auto [entry, inserted] = compilation_directories.try_emplace(
                line_table->unsigned_value, directory->string_value);
            if (!inserted && entry->second != directory->string_value) entry->second.clear();
        }
    }
    for (const auto& line : lines.ranges) {
        if (line.begin >= line.end || !line.line || line.source_path.empty()) continue;
        auto source = line.source_path;
        const auto directory = compilation_directories.find(line.unit_offset);
        if (!source.starts_with('/') && !source.starts_with('\\') && !(source.size() >= 2 && source[1] == ':') &&
            directory != compilation_directories.end() && !directory->second.empty()) {
            const auto separator = directory->second.ends_with('/') ? "" : "/";
            source = directory->second + separator + source;
        }
        out.lines.push_back({line.begin, line.end-line.begin, std::move(source), ".debug_line", line.line,
            line.column ? std::optional<std::uint32_t>(line.column) : std::nullopt});
    }
    if (out.lines.empty()) issue(out, "no_line_ranges", "The parsed DWARF line programs supplied no source ranges");
}
void parse_pe(DebugMaterials& out, Bytes bytes, std::optional<Bytes> symbols) {
    out.format = "pe"; out.address_kind = "pe-rva";
    out.metadata["parserScope"] = "PE CodeView RSDS, MSF7 DBI, C13 line/file tables with local or PDB /names strings; no type-server or symbol-server lookup";
    const auto parsed = parse_pe_debug(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed) { issue(out, "pe_debug_unavailable", parsed.error); return; }
    out.parsed = true;
    const auto& pe = *parsed.info;
    out.metadata["architecture"] = machine_name(pe.architecture);
    out.metadata["machine"] = pe.machine;
    const auto exports = parse_pe_exports(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (exports) {
        out.metadata["exports"] = Json::array();
        out.metadata["exportModule"] = exports.info->module_name;
        for (const auto& entry : exports.info->exports) {
            Json row{{"ordinal",entry.ordinal},{"rva",entry.rva},{"names",entry.names}};
            if(entry.forwarder) row["forwarder"] = *entry.forwarder;
            out.metadata["exports"].push_back(std::move(row));
        }
    } else issue(out, "pe_exports_unavailable", exports.error);
    out.metadata["imageBase"] = pe.image_base;
    out.metadata["sections"] = Json::array();
    std::vector<CodeViewSectionMapping> mappings;
    for (std::size_t index=0; index<pe.sections.size(); ++index) {
        const auto& section = pe.sections[index];
        out.metadata["sections"].push_back({{"index", index+1}, {"name", section.name}, {"rva", section.virtual_address},
            {"size", std::max(section.virtual_size, section.raw_size)}});
        if (index < std::numeric_limits<std::uint16_t>::max())
            mappings.push_back({static_cast<std::uint16_t>(index+1), section.virtual_address, std::max(section.virtual_size, section.raw_size)});
    }
    if (pe.rsds) out.metadata["recordedPdb"] = {{"path", pe.rsds->pdb_path}, {"age", pe.rsds->age}, {"opened", false}};
    if (!symbols) { issue(out, "explicit_symbols_required", "PE source ranges require an explicit --symbols / launch symbolFile; embedded PDB paths are not opened"); return; }
    out.metadata["symbolSelection"] = "explicit-local-file";
    const auto address_sections=parse_pe_address_sections(std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    auto symbols_result=pdb::read_pdb_symbols(*symbols);
    if(symbols_result) {
        Json rows=Json::array();
        for(const auto& symbol:symbols_result.symbols){
            if(rows.size()>=200000)break;
            Json row{{"name",symbol.name},{"kind",static_cast<unsigned>(symbol.kind)},{"section",symbol.section},{"offset",symbol.offset}};
            if(symbol.length)row["length"]=*symbol.length;
            if(symbol.module_index)row["moduleIndex"]=*symbol.module_index;
            if(address_sections&&symbol.section>0&&symbol.section<=address_sections.table->sections.size()){
                const auto& section=address_sections.table->sections[symbol.section-1];
                const auto rva=static_cast<std::uint64_t>(section.virtual_address)+symbol.offset;
                if(symbol.offset<std::max(section.virtual_size,section.raw_size)&&rva<=UINT32_MAX)
                    row["rva"]=rva;
                if(symbol.offset<section.raw_size)row["fileOffset"]=static_cast<std::uint64_t>(section.raw_offset)+symbol.offset;
            }
            rows.push_back(std::move(row));
        }
        out.metadata["pdbSymbols"]={{"count",symbols_result.symbols.size()},
            {"unsupportedCount",symbols_result.unsupported.size()},{"rows",rows}};
    }else issue(out,"pdb_symbols_unavailable",symbols_result.message,"symbol records");
    auto tpi_stream=extract_msf_stream(*symbols,2);
    if(auto data=std::get_if<std::vector<std::byte>>(&tpi_stream)){
        auto types=pdb::read_tpi(*data);
        if(auto records=std::get_if<pdb::TpiStream>(&types)){
            Json rows=Json::array();
            for(const auto& record:records->records){
                if(rows.size()>=100000)break;
                Json row{{"id",record.type_index},{"kind",record.kind}};
                if(auto v=std::get_if<pdb::PointerRecord>(&record.value))row["pointer"]={{"type",v->type},{"attributes",v->attributes}};
                else if(auto v=std::get_if<pdb::ModifierRecord>(&record.value))row["modifier"]={{"type",v->type},{"attributes",v->attributes}};
                else if(auto v=std::get_if<pdb::ArgListRecord>(&record.value))row["arguments"]=v->arguments;
                else if(auto v=std::get_if<pdb::ProcedureRecord>(&record.value))row["procedure"]={{"returnType",v->return_type},{"callingConvention",v->calling_convention},{"parameterCount",v->parameter_count},{"argumentList",v->argument_list}};
                else row["unsupported"]=true;
                rows.push_back(std::move(row));
            }
            out.metadata["pdbTypes"]={{"count",records->records.size()},{"rows",rows}};
            auto lookup=pdb::build_symbol_lookup(std::move(symbols_result),std::move(types),address_sections.table);
            if(lookup) {
                out.metadata["pdbLookup"]={{"symbols",lookup.lookup->symbol_count()},{"types",lookup.lookup->type_count()},
                    {"unsupportedSymbols",lookup.lookup->unsupported_symbols().size()},
                    {"addressSource","selected PE section table; preferred image base only"}};
                out.pdb_lookup=std::make_shared<const pdb::SymbolLookup>(std::move(*lookup.lookup));
            } else issue(out,"pdb_lookup_unavailable",lookup.message,"selected PDB");
        }else issue(out,"pdb_types_unavailable",std::get<pdb::TpiError>(types).message,"TPI stream 2");
    }
    auto dbi_stream = extract_msf_stream(*symbols, 3);
    if (const auto error = std::get_if<MsfError>(&dbi_stream)) {
        issue(out, "pdb_dbi_stream_unavailable", msf_reason(error->code), "DBI stream 3", error->offset, "symbols-file"); return;
    }
    const auto& dbi_bytes = std::get<std::vector<std::byte>>(dbi_stream);
    const auto dbi = pdb::read_dbi(reinterpret_cast<const std::uint8_t*>(dbi_bytes.data()), dbi_bytes.size());
    if (dbi.status != pdb::DbiStatus::ok) {
        if (dbi.status == pdb::DbiStatus::unsupported_version) out.status = "unsupported";
        issue(out, "pdb_dbi_unavailable", dbi.error, {}, dbi.error_offset, "dbi-stream"); return;
    }
    const auto names = read_pdb_global_strings(*symbols);
    const auto global_strings = std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(names.data()), names.size());
    out.metadata["modules"] = Json::array();
    if (dbi.header) out.metadata["dbi"] = {{"version", dbi.header->version}, {"age", dbi.header->age}, {"machine", dbi.header->machine}};
    for (const auto& module : dbi.modules) {
        out.metadata["modules"].push_back({{"name", module.module_name}, {"object", module.object_name},
            {"symbolStream", module.symbol_stream ? Json(*module.symbol_stream) : Json(nullptr)}, {"c13Bytes", module.c13_bytes}});
        if (!module.c13_bytes) {
            if (module.c11_bytes) issue(out, "pdb_c11_unsupported", "Module has C11 lines; only C13 lines are supported", module.module_name);
            continue;
        }
        if (!module.symbol_stream) { issue(out, "pdb_module_stream_missing", "C13 module has no explicit symbol stream", module.module_name); continue; }
        auto stream = extract_msf_stream(*symbols, *module.symbol_stream);
        if (const auto error = std::get_if<MsfError>(&stream)) {
            issue(out, "pdb_module_stream_unavailable", msf_reason(error->code), module.module_name, error->offset, "symbols-file"); continue;
        }
        const auto& material = std::get<std::vector<std::byte>>(stream);
        const auto begin = std::uint64_t(module.symbol_bytes) + module.c11_bytes;
        if (begin > material.size() || module.c13_bytes > material.size()-begin) {
            issue(out, "pdb_c13_range_unavailable", "DBI C13 byte range is outside the supplied module stream", module.module_name, begin, "module-stream"); continue;
        }
        const auto c13 = parse_codeview_c13_lines(reinterpret_cast<const std::uint8_t*>(material.data()+begin), module.c13_bytes, {}, global_strings);
        if (!c13) { issue(out, "pdb_c13_unavailable", c13.message, module.module_name, c13.error_offset, "c13-stream"); continue; }
        const auto converted = codeview_lines_to_records(c13.lines, mappings, u8(out.program));
        if (!converted) { issue(out, "pdb_section_mapping_unavailable", converted.message, module.module_name); continue; }
        if (converted.records.size() > max_material_lines - out.lines.size()) {
            issue(out, "line_limit", "Selected modules exceed the source range limit", module.module_name); break;
        }
        for (std::size_t index=0; index<converted.records.size(); ++index) {
            const auto& line = converted.records[index];
            out.lines.push_back({line.section_offset, line.length, line.source_path, module.module_name, line.line,
                c13.lines[index].column_known ? std::optional<std::uint32_t>(line.column) : std::nullopt});
        }
    }
    if (out.lines.empty()) issue(out, "no_pdb_line_ranges", "The supported module streams supplied no usable source ranges");
}
}

DebugMaterials parse_debug_materials(Bytes bytes, const Path& program, std::optional<Bytes> symbols,
                                    const std::optional<Path>& symbols_identity) {
    DebugMaterials out;
    out.program = program; out.symbols = symbols_identity;
    if (bytes.size() > max_artifact_bytes || (symbols && symbols->size() > max_artifact_bytes)) {
        issue(out, "material_limit", "Selected artifact exceeds the input byte limit"); return out;
    }
    if (bytes.size() >= 4 && std::to_integer<unsigned>(bytes[0]) == 0x7f && bytes[1] == std::byte{'E'} && bytes[2] == std::byte{'L'} && bytes[3] == std::byte{'F'}) {
        parse_elf(out, bytes);
        if (symbols) issue(out, "separate_elf_symbols_unsupported", "This reader uses embedded .debug_line only; separate ELF debug companions are not consumed");
    } else if (bytes.size() >= 2 && bytes[0] == std::byte{'M'} && bytes[1] == std::byte{'Z'}) parse_pe(out, bytes, symbols);
    else { out.status = "unsupported"; issue(out, "unsupported_format", "Only explicitly supplied ELF64 or PE program images are supported"); }
    finish(out);
    return out;
}
DebugMaterials load_debug_materials(const Path& root_path, const Path& program, const std::optional<Path>& symbols) {
    DebugMaterials out; out.program = program; out.symbols = symbols;
    if (!local(root_path)) { issue(out, "local_root_required", "An explicit local workspace root is required"); return out; }
    std::error_code error;
    const auto root = fs::weakly_canonical(root_path, error);
    if (error || !fs::is_directory(root, error) || error) { issue(out, "missing_workspace", "The explicit workspace root is unavailable"); return out; }
    const auto selected_program = selected_file(out, root, program, "program");
    if (!selected_program) return out;
    out.program = *selected_program;
    const auto program_bytes = read_selected(out, *selected_program);
    if (!program_bytes) return out;
    std::optional<Path> selected_symbols;
    std::optional<std::vector<std::byte>> symbols_bytes;
    if (symbols) {
        selected_symbols = selected_file(out, root, *symbols, "symbols");
        if (selected_symbols) symbols_bytes = read_selected(out, *selected_symbols);
    }
    auto result = parse_debug_materials(*program_bytes, *selected_program,
        symbols_bytes ? std::optional<Bytes>(Bytes(*symbols_bytes)) : std::nullopt, selected_symbols);
    if (symbols && !selected_symbols) result.symbols = symbols;
    for (const auto& problem : out.issues) result.issues.push_back(problem);
    if (symbols && !symbols_bytes && !result.lines.empty()) result.status = "partial";
    return result;
}
Json load_debug_dwarf_ranges(const Path& root_path, const Path& program,
    std::string_view mode, std::uint64_t offset, std::uint64_t initial_base) {
    DebugMaterials selected;
    selected.program = program;
    Json report{{"format","cxdbg-dwarf-ranges/1"},{"kind","dwarf-ranges"},{"mode",string(mode)},
                {"listOffset",offset},{"initialBase",initial_base},{"matches",Json::array()},{"ok",false}};
    if (!local(root_path)) {
        report["unavailableReason"]="Explicit local root is required";
        return report;
    }
    std::error_code error;
    const auto root = fs::weakly_canonical(root_path,error);
    if(error || !fs::is_directory(root,error) || error) {
        report["unavailableReason"]="Explicit workspace is unavailable";
        return report;
    }
    const auto artifact = selected_file(selected,root,program,"program");
    if (!artifact) { report["issues"]=selected.issues; return report; }
    const auto bytes = read_selected(selected,*artifact);
    if (!bytes) { report["issues"]=selected.issues; return report; }
    ElfError elf_error;
    const auto sections = ElfSections::parse(*bytes,elf_error);
    if (!sections) { report["unavailableReason"]=elf_error.message?elf_error.message:"ELF sections unavailable"; return report; }
    const auto section = mode=="legacy"?sections->debug_ranges():mode=="rnglists"?sections->debug_rnglists():std::nullopt;
    if (!section || offset>section->size || offset>std::numeric_limits<std::size_t>::max()) {
        report["unavailableReason"]="Selected DWARF range section or offset is unavailable";
        return report;
    }
    const auto data = octets(section->bytes);
    const auto result = mode=="legacy"?parse_dwarf_ranges(data,static_cast<std::size_t>(offset),8,DwarfRangeEndian::little,initial_base):
        parse_dwarf_rnglists(data,static_cast<std::size_t>(offset),8,DwarfRangeEndian::little,initial_base);
    report["ok"]=bool(result);
    if (!result) { report["unavailableReason"]=result.message; report["errorCode"]=static_cast<int>(result.error); return report; }
    for (const auto& range : result.ranges) report["matches"].push_back({{"begin",range.begin},{"end",range.end}});
    report["addressKind"]="elf-link-time-virtual-address";
    return report;
}

Json load_debug_dwarf_index(const Path& root,const Path& program,std::string_view table,std::uint64_t base,std::uint64_t index){
    DebugMaterials selected;
    Json result{{"format","cxdbg-dwarf-index/1"},{"kind","dwarf-index"},{"table",string(table)},
        {"base",base},{"index",index},{"ok",false},{"matches",Json::array()}};
    auto artifact=selected_file(selected,root,program,"program");
    if(!artifact){result["unavailableReason"]="explicit program material unavailable";return result;}
    auto bytes=read_selected(selected,*artifact);
    if(!bytes){result["unavailableReason"]="program material could not be read";return result;}
    ElfError error;auto sections=ElfSections::parse(*bytes,error);
    if(!sections){result["unavailableReason"]=error.message?error.message:"ELF sections unavailable";return result;}
    if(table=="string-offsets"){
        auto offsets=sections->debug_str_offsets(),strings=sections->debug_str();
        if(!offsets||!strings){result["unavailableReason"]="required DWARF string sections unavailable";return result;}
        auto resolved=resolve_dwarf_string_offset(offsets->bytes,strings->bytes,base,index,DwarfStringOffsetsEndian::little);
        if(!resolved){result["unavailableReason"]=resolved.message;return result;}
        result["matches"].push_back({{"stringOffset",resolved.string_offset},{"value",resolved.value}});
    }else if(table=="address"){
        auto addresses=sections->debug_addr();
        if(!addresses){result["unavailableReason"]=".debug_addr unavailable";return result;}
        auto data=octets(addresses->bytes);
        std::optional<std::uint8_t> width;
        for(std::size_t at=0;at<data.size();){
            auto parsed=parse_dwarf_address_table(data,at,DwarfAddressTableEndian::little);
            if(!parsed)break;
            if(parsed.contribution_base==base){width=parsed.address_size;break;}
            if(parsed.end_offset<=at)break;
            at=static_cast<std::size_t>(parsed.end_offset);
        }
        if(!width){result["unavailableReason"]="address table base unavailable";return result;}
        auto resolved=resolve_dwarf_address_index(data,base,index,*width,DwarfAddressTableEndian::little);
        if(!resolved){result["unavailableReason"]=resolved.message;return result;}
        result["matches"].push_back({{"address",resolved.address},{"addressSize",*width}});
    }else {result["unavailableReason"]="unknown DWARF table";return result;}
    result["ok"]=true;return result;
}

Json debug_materials_json(const DebugMaterials& material) {
    Json lines = Json::array();
    for (const auto& line : material.lines) lines.push_back(line_json(line));
    return {{"format", "cxdbg-symbols/1"}, {"program", u8(material.program)},
        {"symbols", material.symbols ? Json(u8(*material.symbols)) : Json(nullptr)}, {"artifactFormat", material.format},
        {"addressKind", material.address_kind}, {"status", material.status}, {"parsed", material.parsed},
        {"capabilities", {{"sourceLineRanges", !material.lines.empty()}, {"sourceContent", false},
            {"runtimeAddressRelocation", false}, {"functionOrVariableTypes", false}, {"sourceBreakpoints", false},
            {"symbolNameQueries",bool(material.pdb_lookup)||bool(material.dwarf_dies)},
            {"pdbTypeRecordQueries",bool(material.pdb_lookup)},{"dwarfDieQueries",bool(material.dwarf_dies)},
            {"symbolServer", false}, {"embeddedPathsOpened", false}}},
        {"metadata", material.metadata}, {"sources", debug_material_sources(material)}, {"ranges", lines}, {"issues", material.issues}};
}
Json debug_material_sources(const DebugMaterials& material) {
    std::map<string, std::pair<string,std::size_t>> sources;
    for (const auto& line : material.lines) {
        auto& value = sources[source_key(line.source)];
        value.first = line.source; ++value.second;
    }
    Json result = Json::array();
    for (const auto& [key, value] : sources) result.push_back({{"name", source_name(value.first)},
        {"origin", "Explicit local debug material; recorded source content is not opened"},
        {"adapterData", {{"recordedPath", value.first}, {"rangeCount", value.second}, {"addressKind", material.address_kind}, {"program", u8(material.program)}}}});
    return result;
}
Json debug_material_line_lookup(const DebugMaterials& material, const string& source, std::uint32_t line,
                               std::optional<std::uint32_t> column) {
    Json result = {{"source", source}, {"line", line}, {"column", column ? Json(*column) : Json(nullptr)},
        {"addressKind", material.address_kind}, {"matches", Json::array()}};
    std::size_t unknown_columns = 0;
    for (const auto& item : material.lines) {
        if (source_key(item.source) != source_key(source) || item.line != line) continue;
        if (column && !item.column) { ++unknown_columns; continue; }
        if (column && item.column != column) continue;
        result["matches"].push_back(line_json(item));
    }
    if (result["matches"].empty()) result["unavailableReason"] = unknown_columns
        ? "The matching source line has no actual column observation" : "No exact recorded source/line match in the supported materials";
    return result;
}
Json debug_material_offset_lookup(const DebugMaterials& material, std::uint64_t offset) {
    Json result = {{"offset", offset}, {"addressKind", material.address_kind}, {"matches", Json::array()}};
    for (const auto& line : material.lines)
        if (offset >= line.offset && offset-line.offset < line.length) result["matches"].push_back(line_json(line));
    if (result["matches"].empty()) result["unavailableReason"] = "Offset is outside the supplied source ranges; no runtime relocation was applied";
    return result;
}
std::optional<std::uint64_t> debug_material_offset(std::string_view text) {
    if (text.empty()) return {};
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) { text.remove_prefix(2); base = 16; }
    if (text.empty()) return {};
    std::uint64_t result = 0;
    const auto parsed = std::from_chars(text.data(), text.data()+text.size(), result, base);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size()) return {};
    return result;
}
} // namespace cx::debug
