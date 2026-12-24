// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_symbol_queries.hpp"
#include "cxdbg_dwarf_scope_types.hpp"
#include "cxdbg_dwarf_die_index.hpp"
#include "cxdbg_pdb_symbol_lookup.hpp"
#include "cx/core/text.hpp"

#include <algorithm>
#include <limits>
#include <set>

namespace cx::debug {
namespace {
void name_json(Json& row,std::string_view name) {
    if(cx::TextView::check(name)) row["name"]=string(name);
    else {
        Json bytes=Json::array(); for(const auto byte:name) bytes.push_back(static_cast<unsigned char>(byte));
        row["nameBytes"]=std::move(bytes); row["nameEncoding"]="uninterpreted bytes";
    }
}
string die_name(const DwarfDie& die) {
    for(const auto wanted:{std::uint64_t(0x03),std::uint64_t(0x6e),std::uint64_t(0x2007)})
        for(const auto& attribute:die.attributes)
            if(attribute.name==wanted && attribute.has_string_value) return attribute.string_value;
    return {};
}
std::optional<std::pair<std::uint64_t,std::uint64_t>> die_range(const DwarfDie& die) {
    const DwarfDieAttribute *low=nullptr,*high=nullptr;
    for(const auto& attribute:die.attributes) {
        if(attribute.name==0x11) low=&attribute;
        if(attribute.name==0x12) high=&attribute;
    }
    if(!low || !high || low->form!=1 || !low->has_unsigned_value) return std::nullopt;
    auto begin=low->unsigned_value; std::uint64_t end{};
    if(high->form==1 && high->has_unsigned_value) end=high->unsigned_value;
    else {
        const bool constant=high->form==0x05 || high->form==0x06 || high->form==0x07 ||
            high->form==0x0b || high->form==0x0f || high->form==0x0d || high->form==0x21;
        if(!constant) return std::nullopt;
        std::uint64_t length{};
        if(high->has_unsigned_value) length=high->unsigned_value;
        else if(high->has_signed_value && high->signed_value>=0) length=static_cast<std::uint64_t>(high->signed_value);
        else return std::nullopt;
        if(length>std::numeric_limits<std::uint64_t>::max()-begin) return std::nullopt;
        end=begin+length;
    }
    return end>begin?std::optional{std::pair{begin,end}}:std::nullopt;
}
const char* scope_status(DwarfScopeQueryStatus status) {
    switch(status) {
    case DwarfScopeQueryStatus::ok: return "ok";
    case DwarfScopeQueryStatus::invalid_index: return "invalid-index";
    case DwarfScopeQueryStatus::offset_not_found: return "offset-not-found";
    case DwarfScopeQueryStatus::ambiguous_offset: return "ambiguous-offset";
    }
    return "invalid-index";
}
const char* scope_reference_status(DwarfScopeReferenceStatus status) {
    switch(status) {
    case DwarfScopeReferenceStatus::resolved: return "resolved";
    case DwarfScopeReferenceStatus::missing_value: return "missing-value";
    case DwarfScopeReferenceStatus::invalid_unit: return "invalid-unit";
    case DwarfScopeReferenceStatus::offset_overflow: return "offset-overflow";
    case DwarfScopeReferenceStatus::target_not_found: return "target-not-found";
    case DwarfScopeReferenceStatus::ambiguous_target: return "ambiguous-target";
    case DwarfScopeReferenceStatus::unsupported_form: return "unsupported-form";
    case DwarfScopeReferenceStatus::cycle: return "cycle";
    }
    return "unsupported-form";
}
Json scope_reference_json(const DwarfScopeReference& ref) {
    Json row{{"attribute",ref.attribute},{"form",ref.form},{"status",scope_reference_status(ref.status)}};
    if(ref.encoded_value) row["encodedValue"]=*ref.encoded_value;
    if(ref.target_offset) row["targetOffset"]=*ref.target_offset;
    return row;
}
Json scope_types_json(const DwarfScopeTypesResult& scope) {
    Json parents=Json::array(),dies=Json::array(),unresolved=Json::array();
    for(const auto& parent:scope.parents) {
        Json row{{"offset",parent.offset},{"tag",parent.tag}};
        if(parent.name) name_json(row,*parent.name);
        parents.push_back(std::move(row));
    }
    for(const auto& die:scope.dies) {
        Json row{{"offset",die.offset},{"tag",die.tag},{"source",Json::object()},
            {"references",Json::array()}};
        if(die.name) name_json(row,*die.name);
        if(die.source.file) row["source"]["file"]=*die.source.file;
        if(die.source.line) row["source"]["line"]=*die.source.line;
        if(die.source.column) row["source"]["column"]=*die.source.column;
        if(die.source.declaration) row["source"]["declaration"]=*die.source.declaration;
        for(const auto& ref:die.references) row["references"].push_back(scope_reference_json(ref));
        dies.push_back(std::move(row));
    }
    for(const auto& ref:scope.unresolved)
        unresolved.push_back({{"sourceOffset",ref.source_offset},{"reference",scope_reference_json(ref.reference)}});
    return {{"status",scope_status(scope.status)},{"dieOffset",scope.offset},{"offsetDomain",".debug_info"},
        {"parents",std::move(parents)},{"children",scope.children},{"dies",std::move(dies)},
        {"unresolved",std::move(unresolved)},{"invalidTree",scope.invalid_tree}};
}
Json die_json(const DwarfDieIndexResult& index,const DwarfDie& die) {
    Json row{{"recordKind","dwarf-die"},{"offset",die.offset},{"offsetDomain",".debug_info"},
        {"tag",die.tag},{"unitIndex",die.unit_index},{"abbreviation",die.abbreviation_code}};
    if(die.unit_index<index.units.size()) row["unitOffset"]=index.units[die.unit_index].offset;
    const auto name=die_name(die); if(!name.empty()) name_json(row,name);
    row["parentOffset"]=die.parent_index<index.dies.size()?Json(index.dies[die.parent_index].offset):Json(nullptr);
    Json children=Json::array();
    for(const auto child:die.children) if(child<index.dies.size()) children.push_back(index.dies[child].offset);
    row["children"]=std::move(children);
    Json attributes=Json::array();
    for(const auto& attribute:die.attributes) {
        Json value{{"name",attribute.name},{"form",attribute.form}};
        if(attribute.has_unsigned_value) value["unsigned"]=attribute.unsigned_value;
        if(attribute.has_signed_value) value["signed"]=attribute.signed_value;
        if(attribute.has_string_value) {
            if(cx::TextView::check(attribute.string_value)) value["string"]=attribute.string_value;
            else name_json(value,attribute.string_value);
        }
        attributes.push_back(std::move(value));
    }
    row["attributes"]=std::move(attributes);
    if(const auto range=die_range(die)) row["range"]={{"begin",range->first},{"end",range->second},
        {"addressKind","elf-link-time-virtual-address"}};
    return row;
}
Json symbol_json(const pdb::LookupSymbol& value) {
    const auto& symbol=value.symbol;
    Json row{{"recordKind","pdb-symbol"},{"kind",static_cast<unsigned>(symbol.kind)},
        {"section",symbol.section},{"sectionOffset",symbol.offset},{"flags",symbol.flags},
        {"recordOffset",symbol.record_offset}};
    name_json(row,symbol.name);
    if(symbol.length) row["length"]=*symbol.length;
    if(symbol.stream_index) row["streamIndex"]=*symbol.stream_index;
    if(symbol.module_index) row["moduleIndex"]=*symbol.module_index;
    if(value.rva) row["rva"]=*value.rva;
    if(value.preferred_va) row["preferredVa"]=*value.preferred_va;
    return row;
}
Json report(const DebugMaterials& material,std::string kind,bool available) {
    Json result{{"kind",std::move(kind)},{"ok",available},{"addressKind",material.address_kind},{"matches",Json::array()}};
    if(!available) result["unavailableReason"]="Required supported index is unavailable in the explicitly selected artifacts";
    return result;
}
}
Json debug_material_symbol_lookup(const DebugMaterials& material,std::string_view name,bool prefix,std::size_t limit) {
    auto result=report(material,"symbol-name",bool(material.pdb_lookup)||bool(material.dwarf_dies));
    result["name"]=string(name); result["prefix"]=prefix;
    limit=std::clamp<std::size_t>(limit,1,4096); std::size_t total=0;
    if(material.pdb_lookup) {
        const auto symbols=prefix?material.pdb_lookup->prefix(name):material.pdb_lookup->exact(name);
        total+=symbols.size();
        for(const auto& value:symbols) if(result["matches"].size()<limit) result["matches"].push_back(symbol_json(value));
    }
    if(material.dwarf_dies) for(const auto& die:material.dwarf_dies->dies) {
        bool found=false;
        for(const auto& attribute:die.attributes)
            if((attribute.name==0x03 || attribute.name==0x6e || attribute.name==0x2007) && attribute.has_string_value &&
               (prefix?attribute.string_value.starts_with(name):attribute.string_value==name)) found=true;
        if(!found) continue;
        ++total; if(result["matches"].size()<limit) result["matches"].push_back(die_json(*material.dwarf_dies,die));
    }
    result["total"]=total; result["truncated"]=total>result["matches"].size(); return result;
}
Json debug_material_type_lookup(const DebugMaterials& material,std::uint32_t index) {
    auto result=report(material,"pdb-type",bool(material.pdb_lookup)); result["typeIndex"]=index;
    if(!material.pdb_lookup) return result;
    const auto type=material.pdb_lookup->type(index);
    if(!type) return result;
    Json row{{"typeIndex",type->record.type_index},{"kind",type->record.kind},
        {"layout",type->layout==pdb::TypeLayout::supported?"supported-record":"unsupported-record"}};
    std::visit([&](const auto& value) {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,pdb::PointerRecord>) row["pointer"]={{"type",value.type},{"attributes",value.attributes}};
        else if constexpr(std::is_same_v<T,pdb::ModifierRecord>) row["modifier"]={{"type",value.type},{"attributes",value.attributes}};
        else if constexpr(std::is_same_v<T,pdb::ArgListRecord>) row["arguments"]=value.arguments;
        else if constexpr(std::is_same_v<T,pdb::ProcedureRecord>) row["procedure"]={{"returnType",value.return_type},
            {"callingConvention",value.calling_convention},{"attributes",value.attributes},
            {"parameterCount",value.parameter_count},{"argumentList",value.argument_list}};
        else row["rawByteCount"]=value.raw.size();
    },type->record.value);
    result["matches"].push_back(std::move(row)); return result;
}
Json debug_material_die_lookup(const DebugMaterials& material,std::optional<std::uint64_t> offset,std::size_t limit) {
    auto result=report(material,"dwarf-die",bool(material.dwarf_dies));
    result["offsetDomain"]=".debug_info";
    if(offset) result["dieOffset"]=*offset;
    if(!material.dwarf_dies) return result;
    if(offset) result["scope"]=scope_types_json(describe_dwarf_scope_types(*material.dwarf_dies,*offset));
    limit=std::clamp<std::size_t>(limit,1,4096); std::size_t total=0;
    for(const auto& die:material.dwarf_dies->dies) if(!offset || die.offset==*offset) {
        ++total; if(result["matches"].size()<limit) result["matches"].push_back(die_json(*material.dwarf_dies,die));
    }
    result["total"]=total; result["truncated"]=total>result["matches"].size(); return result;
}
Json debug_material_symbol_offset_lookup(const DebugMaterials& material,std::uint64_t offset,std::size_t limit) {
    auto result=report(material,"symbol-offset",bool(material.pdb_lookup)||bool(material.dwarf_dies));
    result["offset"]=offset; limit=std::clamp<std::size_t>(limit,1,4096); std::size_t total=0;
    if(material.pdb_lookup && offset<=UINT32_MAX) {
        const auto symbols=material.pdb_lookup->at_rva(static_cast<std::uint32_t>(offset)); total+=symbols.size();
        for(const auto& symbol:symbols) if(result["matches"].size()<limit) result["matches"].push_back(symbol_json(symbol));
    }
    if(material.dwarf_dies) for(const auto& die:material.dwarf_dies->dies)
        if(die.tag==0x2e) if(const auto range=die_range(die);range && offset>=range->first && offset<range->second) {
            ++total; if(result["matches"].size()<limit) result["matches"].push_back(die_json(*material.dwarf_dies,die));
        }
    result["total"]=total; result["truncated"]=total>result["matches"].size(); return result;
}
std::optional<string> debug_material_function_name(const DebugMaterials& material,std::uint64_t offset) {
    const auto found=debug_material_symbol_offset_lookup(material,offset,4096);
    if(found.value("truncated",false)) return std::nullopt;
    std::set<string> names;
    for(const auto& row:found["matches"]) if(row.contains("name")) {
        if(row.value("recordKind",string{})=="pdb-symbol" &&
           row["kind"]!=static_cast<unsigned>(pdb::SymbolKind::global_proc32) &&
           row["kind"]!=static_cast<unsigned>(pdb::SymbolKind::local_proc32)) continue;
        names.insert(row["name"].get<string>());
    }
    return names.size()==1?std::optional<string>{*names.begin()}:std::nullopt;
}
std::optional<std::uint64_t> debug_material_function_entry(const DebugMaterials& material,std::string_view name) {
    if(name.empty()) return std::nullopt;
    std::set<std::uint64_t> entries;
    if(material.pdb_lookup) for(const auto& value:material.pdb_lookup->exact(name)) {
        if((value.symbol.kind==pdb::SymbolKind::global_proc32 || value.symbol.kind==pdb::SymbolKind::local_proc32) && value.rva)
            entries.insert(*value.rva);
    }
    if(material.dwarf_dies) for(const auto& die:material.dwarf_dies->dies) {
        if(die.tag!=0x2e) continue;
        bool matches=false,declaration=false;
        for(const auto& attribute:die.attributes) {
            if((attribute.name==0x03 || attribute.name==0x6e || attribute.name==0x2007) &&
               attribute.has_string_value && attribute.string_value==name) matches=true;
            if(attribute.name==0x3c && (attribute.form==0x19 ||
               (attribute.has_unsigned_value && attribute.unsigned_value!=0) ||
               (attribute.has_signed_value && attribute.signed_value!=0))) declaration=true;
        }
        if(matches && !declaration) if(const auto range=die_range(die)) entries.insert(range->first);
    }
    return entries.size()==1?std::optional<std::uint64_t>{*entries.begin()}:std::nullopt;
}
} // namespace cx::debug
