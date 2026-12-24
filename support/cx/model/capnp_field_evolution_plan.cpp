// SPDX-License-Identifier: Apache-2.0
#include "capnp_field_evolution_plan.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

bool same_type(const ResolvedType& a, const ResolvedType& b) {
    if (a.kind!=b.kind || a.declaration!=b.declaration || a.arguments.size()!=b.arguments.size()) return false;
    for (std::size_t i=0;i<a.arguments.size();++i)
        if (!same_type(a.arguments[i],b.arguments[i])) return false;
    return true;
}

bool same_default(const DefaultValue& a, const DefaultValue& b) {
    if (a.explicit_value!=b.explicit_value || a.bits!=b.bits || a.text!=b.text ||
        a.elements.size()!=b.elements.size() || a.names!=b.names) return false;
    for (std::size_t i=0;i<a.elements.size();++i)
        if (!same_default(a.elements[i],b.elements[i])) return false;
    return true;
}

std::string source_type(const Type& t) {
    std::string out=t.name;
    if (!t.arguments.empty()) {
        out+="(";
        for (std::size_t i=0;i<t.arguments.size();++i) {
            if (i) out+=", ";
            out+=source_type(t.arguments[i]);
        }
        out+=")";
    }
    return out;
}

void collect_declarations(const std::vector<Declaration>& declarations,
                          const std::string& prefix,
                          std::map<std::string,const Declaration*>& out,
                          bool& unsupported) {
    for (const auto& d:declarations) {
        const std::string name=prefix.empty()?d.name:prefix+"."+d.name;
        out.emplace(name,&d);
        if (d.kind==Kind::structure && !d.generic_parameters.empty()) unsupported=true;
        collect_declarations(d.nested,name,out,unsupported);
    }
}

const StructureLayout* find_structure(const LayoutDocument& doc,const std::string& name) {
    auto it=std::find_if(doc.structures.begin(),doc.structures.end(),[&](const auto& s){return s.name==name;});
    return it==doc.structures.end()?nullptr:&*it;
}

FieldEvolutionEntry make_entry(const std::string& declaration,const FieldLayout* oldf,
                               const FieldLayout* newf) {
    FieldEvolutionEntry e;
    e.declaration=declaration;
    e.has_old_field=oldf!=nullptr; e.has_new_field=newf!=nullptr;
    if (oldf) {
        e.ordinal=oldf->ordinal; e.old_name=oldf->name; e.old_type=oldf->type;
        e.old_storage=oldf->storage; e.old_bit_offset=oldf->bit_offset;
        e.old_pointer_index=oldf->pointer_index; e.old_discriminant=oldf->discriminant;
        e.old_default=oldf->default_value;
    }
    if (newf) {
        e.ordinal=newf->ordinal; e.new_name=newf->name; e.new_type=newf->type;
        e.new_storage=newf->storage; e.new_bit_offset=newf->bit_offset;
        e.new_pointer_index=newf->pointer_index; e.new_discriminant=newf->discriminant;
        e.new_default=newf->default_value;
    }
    if (!oldf) {
        e.status=FieldPlanStatus::added_with_default;
        e.explanation="Field ordinal is new; the new schema supplies its default when absent.";
    } else if (!newf) {
        e.status=FieldPlanStatus::removed;
        e.explanation="Field ordinal has no destination field; its value cannot be mapped.";
    } else if (!same_type(oldf->type,newf->type)) {
        e.status=FieldPlanStatus::incompatible_type;
        e.explanation="The resolved wire type or referenced declaration changed.";
    } else if (oldf->discriminant!=newf->discriminant) {
        e.status=FieldPlanStatus::incompatible_union;
        e.explanation="Union membership or discriminant changed; the active arm cannot be assumed.";
    } else if (oldf->storage!=newf->storage) {
        e.status=FieldPlanStatus::incompatible_storage;
        e.explanation="The field's data or pointer storage form changed.";
    } else if (oldf->storage==FieldStorage::data ? oldf->default_value.bits!=newf->default_value.bits :
               !same_default(oldf->default_value,newf->default_value)) {
        e.status=FieldPlanStatus::default_changed;
        e.requires_reencode=true;
        e.explanation="The effective schema default changed; preserve logical values through explicit decode/re-encode (scalar defaults use XOR masks).";
    } else {
        const bool moved=oldf->bit_offset!=newf->bit_offset || oldf->pointer_index!=newf->pointer_index;
        e.status=moved?FieldPlanStatus::safe_move:FieldPlanStatus::safe_same_slot;
        e.requires_reencode=moved;
        e.explanation=moved?"Same ordinal and resolved type; the known field moved to a new layout slot.":
                             "Same ordinal, resolved type, union arm, and layout slot.";
    }
    return e;
}

} // namespace

FieldEvolutionPlan plan_field_evolution(const LayoutDocument& old_layout,
                                        const LayoutDocument& new_layout,
                                        const Document& old_document,
                                        const Document& new_document) {
    FieldEvolutionPlan result;
    std::map<std::string,const Declaration*> old_decls,new_decls;
    bool unsupported=false;
    collect_declarations(old_document.declarations,"",old_decls,unsupported);
    collect_declarations(new_document.declarations,"",new_decls,unsupported);
    if(!old_document.imports.empty()||!new_document.imports.empty()) {
        result.wire_preservation_known=false;
        result.unknowns.emplace_back("Imported declaration identity is not resolved by this local field plan.");
    }
    if(!old_layout.enumerations.empty()||!new_layout.enumerations.empty()) {
        result.wire_preservation_known=false;
        result.unknowns.emplace_back("Enum declaration evolution is outside this structure-field mapping plan.");
    }
    if (unsupported) {
        result.wire_preservation_known=false;
        result.unknowns.emplace_back("Generic structure wire layout is not interpreted.");
    }

    std::set<std::string> names;
    for (const auto& s:old_layout.structures) names.insert(s.name);
    for (const auto& s:new_layout.structures) names.insert(s.name);
    for (const auto& name:names) {
        StructureEvolutionPlan sp; sp.declaration=name;
        const auto* old_s=find_structure(old_layout,name);
        const auto* new_s=find_structure(new_layout,name);
        sp.has_old_declaration=old_s!=nullptr; sp.has_new_declaration=new_s!=nullptr;
        if (!old_s || !new_s) {
            sp.wire_preservation_known=false;
            sp.explanation="Structure declaration is present on only one side; no field mapping is inferred.";
            sp.fields.push_back(make_entry(name,nullptr,nullptr));
            sp.fields.back().status=FieldPlanStatus::unknown_declaration;
            result.unknowns.push_back(name+": declaration missing from one layout");
        } else {
            std::map<std::uint16_t,const FieldLayout*> old_fields,new_fields;
            for (const auto& f:old_s->fields) old_fields.emplace(f.ordinal,&f);
            for (const auto& f:new_s->fields) new_fields.emplace(f.ordinal,&f);
            std::set<std::uint16_t> ordinals;
            for (const auto& [o,f]:old_fields) { (void)f; ordinals.insert(o); }
            for (const auto& [o,f]:new_fields) { (void)f; ordinals.insert(o); }
            for (auto ordinal:ordinals) {
                const auto oi=old_fields.find(ordinal),ni=new_fields.find(ordinal);
                auto entry=make_entry(name,oi==old_fields.end()?nullptr:oi->second,
                                           ni==new_fields.end()?nullptr:ni->second);
                if(old_s->discriminant_bit_offset!=new_s->discriminant_bit_offset &&
                   (entry.old_discriminant||entry.new_discriminant)) {
                    entry.status=FieldPlanStatus::incompatible_union;
                    entry.explanation="The union discriminator storage changed; no direct wire preservation is inferred.";
                }
                if(entry.status!=FieldPlanStatus::safe_same_slot&&entry.status!=FieldPlanStatus::added_with_default)
                    sp.wire_preservation_known=false;
                sp.fields.push_back(std::move(entry));
            }
            sp.explanation="Known fields are paired by declaration name and stable ordinal. Added fields use the new layout default.";
        }
        if (!old_decls.contains(name) || !new_decls.contains(name)) {
            sp.wire_preservation_known=false;
            result.unknowns.push_back(name+": layout declaration has no matching source declaration");
        } else {
            auto map_source=[&](const Declaration& source,const StructureLayout* computed) {
                for(const auto& f:source.fields) {
                    const bool represented=computed&&std::any_of(computed->fields.begin(),computed->fields.end(),
                        [&](const auto& field){return field.ordinal==f.ordinal;});
                    if(!represented){sp.wire_preservation_known=false;result.unknowns.push_back(name+"."+f.name+": source field has no resolved layout mapping");}
                }
            };
            map_source(*old_decls.at(name),old_s);
            map_source(*new_decls.at(name),new_s);
        }
        result.wire_preservation_known=result.wire_preservation_known&&sp.wire_preservation_known;
        result.structures.push_back(std::move(sp));
    }
    return result;
}

} // namespace cx::model::capnp::schema
