// SPDX-License-Identifier: Apache-2.0
#include "capnp_evolution.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <utility>

namespace cx::model::capnp::schema {
namespace {
using DeclMap=std::map<std::string,const Declaration*>;
void collect(const std::vector<Declaration>& ds,const std::string& parent,DeclMap& out) {
    for(const auto& d:ds) {
        const auto name=parent.empty()?d.name:parent+"."+d.name;
        out.emplace(name,&d); collect(d.nested,name,out);
    }
}
void add(EvolutionReport& r,EvolutionKind k,const std::string& decl,const std::string& subj,
         std::string msg,const Location* oldl,const Location* newl,Compatibility c) {
    EvolutionChange x; x.kind=k; x.declaration=decl; x.subject=subj; x.message=std::move(msg);
    if(oldl){x.old_location=*oldl;x.has_old_location=true;} if(newl){x.new_location=*newl;x.has_new_location=true;}
    x.compatibility=c; if(c==Compatibility::incompatible) r.compatibility=c;
    else if(c==Compatibility::unknown && r.compatibility==Compatibility::compatible) r.compatibility=c;
    r.changes.push_back(std::move(x));
}
template<class T> std::string type_text(const T& t) { std::string s=t.name; if(!t.arguments.empty()){s+="("; for(std::size_t i=0;i<t.arguments.size();++i){if(i)s+=", ";s+=type_text(t.arguments[i]);} s+=")";} return s; }
bool parameter_lists_equal(const std::vector<interface_model::Parameter>& a,
                           const std::vector<interface_model::Parameter>& b) {
    if (a.size()!=b.size()) return false;
    for(std::size_t i=0;i<a.size();++i)
        if(a[i].name!=b[i].name || type_text(a[i].type)!=type_text(b[i].type)) return false;
    return true;
}
Location method_location(const interface_model::Method& method) {
    return {method.location.offset,method.location.line,method.location.column};
}
void compare_methods(const std::string& name,const Declaration& a,const Declaration& b,EvolutionReport& r) {
    std::map<unsigned,const interface_model::Method*> x,y;
    for(const auto& m:a.interface_methods) x[m.ordinal]=&m;
    for(const auto& m:b.interface_methods) y[m.ordinal]=&m;
    for(const auto& [ordinal,old_method]:x) {
        const auto old_location=method_location(*old_method);
        auto found=y.find(ordinal);
        if(found==y.end()) {
            add(r,EvolutionKind::method_removed,name,old_method->name,"Method ordinal removed",
                &old_location,nullptr,Compatibility::unknown);
            continue;
        }
        const auto& new_method=*found->second;
        const auto new_location=method_location(new_method);
        if(old_method->name!=new_method.name ||
           !parameter_lists_equal(old_method->parameters,new_method.parameters) ||
           !parameter_lists_equal(old_method->results,new_method.results))
            add(r,EvolutionKind::method_signature_changed,name,new_method.name,"Method signature changed at same ordinal",
                &old_location,&new_location,Compatibility::unknown);
    }
    for(const auto& [ordinal,new_method]:y) if(!x.contains(ordinal)) {
        const auto new_location=method_location(*new_method);
        add(r,EvolutionKind::method_added,name,new_method->name,"Method ordinal added",
            nullptr,&new_location,Compatibility::unknown);
    }
}
void compare_annotation_declarations(const Document& a,const Document& b,EvolutionReport& r) {
    std::map<std::string,const AnnotationDeclaration*> x,y;
    for(const auto& annotation:a.annotation_declarations) x.emplace(annotation.name,&annotation);
    for(const auto& annotation:b.annotation_declarations) y.emplace(annotation.name,&annotation);
    for(const auto& [name,old_annotation]:x) {
        auto found=y.find(name);
        if(found==y.end()) {
            add(r,EvolutionKind::annotation_declaration_removed,name,name,"Annotation declaration removed",
                &old_annotation->location,nullptr,Compatibility::unknown);
            continue;
        }
        const auto& new_annotation=*found->second;
        if(old_annotation->id!=new_annotation.id ||
           old_annotation->targets!=new_annotation.targets ||
           type_text(old_annotation->value_type)!=type_text(new_annotation.value_type))
            add(r,EvolutionKind::annotation_declaration_changed,name,name,"Annotation declaration metadata changed",
                &old_annotation->location,&new_annotation.location,Compatibility::unknown);
    }
    for(const auto& [name,new_annotation]:y) if(!x.contains(name))
        add(r,EvolutionKind::annotation_declaration_added,name,name,"Annotation declaration added",
            nullptr,&new_annotation->location,Compatibility::unknown);
}
void compare_applications(EvolutionReport& r,const std::string& decl,const std::string& subject,
                          const std::vector<AnnotationApplication>& a,
                          const std::vector<AnnotationApplication>& b,
                          const Location* old_location,const Location* new_location) {
    const bool equal=a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),
        [](const auto& x,const auto& y){return x.name==y.name && x.expression==y.expression;});
    if(!equal)
        add(r,EvolutionKind::annotation_applications_changed,decl,subject,
            "Annotation application source metadata changed",old_location,new_location,Compatibility::unknown);
}
void compare_decl(const std::string& name,const Declaration& a,const Declaration& b,EvolutionReport& r) {
    if(a.kind!=b.kind){add(r,EvolutionKind::declaration_kind_changed,name,name,"Declaration kind changed",&a.location,&b.location,Compatibility::incompatible);return;}
    if(a.id!=b.id) {
        const bool explicit_change = a.id.has_value() && b.id.has_value();
        add(r,EvolutionKind::declaration_id_changed,name,name,
            explicit_change ? "Explicit declaration ID changed" : "Explicit declaration ID presence changed",
            &a.location,&b.location,
            explicit_change ? Compatibility::incompatible : Compatibility::unknown);
    }
    compare_applications(r,name,name,a.annotations,b.annotations,&a.location,&b.location);
    if(a.generic_parameters!=b.generic_parameters)
        add(r,EvolutionKind::generic_parameters_changed,name,name,
            "Generic declaration parameters changed",
            &a.location,&b.location,Compatibility::unknown);
    if(a.kind==Kind::structure) {
        std::map<unsigned,const Field*> x,y; for(auto& f:a.fields)x[f.ordinal]=&f; for(auto& f:b.fields)y[f.ordinal]=&f;
        std::map<std::string,const Field*> unmatched_new;
        for(auto [ord,f]:y) if(!x.contains(ord)) unmatched_new.emplace(f->name,f);
        for(auto [ord,f]:x) {
            const Field* g=nullptr;
            auto it=y.find(ord);
            if(it!=y.end()) g=it->second;
            else if(auto moved=unmatched_new.find(f->name);moved!=unmatched_new.end()) {
                g=moved->second;
                unmatched_new.erase(moved);
                add(r,EvolutionKind::field_ordinal_changed,name,f->name,
                    "Field ordinal changed from "+std::to_string(ord)+" to "+std::to_string(g->ordinal),
                    &f->location,&g->location,Compatibility::incompatible);
            } else {
                add(r,EvolutionKind::field_removed,name,f->name,"Field ordinal removed",
                    &f->location,nullptr,Compatibility::incompatible);
                continue;
            }
            compare_applications(r,name,g->name,f->annotations,g->annotations,&f->location,&g->location);
            if(f->name!=g->name)add(r,EvolutionKind::field_renamed,name,f->name+" -> "+g->name,"Field name changed at the same ordinal",&f->location,&g->location,Compatibility::unknown);
            if(type_text(f->type)!=type_text(g->type))add(r,EvolutionKind::field_type_changed,name,g->name,"Field type changed",&f->location,&g->location,Compatibility::incompatible);
            if(f->default_expression!=g->default_expression)add(r,EvolutionKind::field_default_changed,name,g->name,"Field default expression changed",&f->location,&g->location,Compatibility::incompatible);
            if(f->union_member!=g->union_member)add(r,EvolutionKind::field_union_membership_changed,name,g->name,"Union membership changed",&f->location,&g->location,Compatibility::incompatible);
        }
        for(auto [ord,f]:y)if(!x.contains(ord) && unmatched_new.contains(f->name))add(r,EvolutionKind::field_added,name,f->name,"Field ordinal added",nullptr,&f->location,Compatibility::compatible);
    } else if(a.kind==Kind::interface_type) {
        if(a.interface_extends!=b.interface_extends)
            add(r,EvolutionKind::interface_bases_changed,name,name,
                "Interface base names or order changed",
                &a.location,&b.location,Compatibility::unknown);
        compare_methods(name,a,b,r);
    } else {
        std::map<unsigned,const Enumerator*> x,y; for(auto& e:a.enumerators)x[e.ordinal]=&e; for(auto& e:b.enumerators)y[e.ordinal]=&e;
        std::map<std::string,const Enumerator*> unmatched_new;
        for(auto [ord,e]:y) if(!x.contains(ord)) unmatched_new.emplace(e->name,e);
        for(auto [ord,e]:x) {
            const Enumerator* n=nullptr;
            auto it=y.find(ord);
            if(it!=y.end()) n=it->second;
            else if(auto moved=unmatched_new.find(e->name);moved!=unmatched_new.end()) {
                n=moved->second;
                unmatched_new.erase(moved);
                add(r,EvolutionKind::enumerator_ordinal_changed,name,e->name,
                    "Enumerator ordinal changed from "+std::to_string(ord)+" to "+std::to_string(n->ordinal),
                    &e->location,&n->location,Compatibility::incompatible);
            } else {
                add(r,EvolutionKind::enumerator_removed,name,e->name,"Enumerator ordinal removed",
                    &e->location,nullptr,Compatibility::incompatible);
                continue;
            }
            compare_applications(r,name,n->name,e->annotations,n->annotations,&e->location,&n->location);
            if(e->name!=n->name)
                add(r,EvolutionKind::enumerator_renamed,name,e->name+" -> "+n->name,
                    "Enumerator name changed at the same ordinal",&e->location,&n->location,Compatibility::unknown);
        }
        for(auto [ord,e]:y)if(!x.contains(ord) && unmatched_new.contains(e->name))
            add(r,EvolutionKind::enumerator_added,name,e->name,"Enumerator ordinal added",nullptr,&e->location,Compatibility::compatible);
    }
}
}
EvolutionReport compare(const Document& old_document,const Document& new_document) {
    EvolutionReport r;
    if(old_document.file_id!=new_document.file_id) {
        std::ostringstream message;
        message << "File ID changed from 0x" << std::hex << old_document.file_id
                << " to 0x" << new_document.file_id;
        add(r,EvolutionKind::file_id_changed,"","file",message.str(),
            old_document.file_id_location ? &*old_document.file_id_location : nullptr,
            new_document.file_id_location ? &*new_document.file_id_location : nullptr,
            Compatibility::unknown);
    }
    const auto& old_imports=old_document.imports;
    const auto& new_imports=new_document.imports;
    const bool imports_equal=old_imports.size()==new_imports.size() &&
        std::equal(old_imports.begin(),old_imports.end(),new_imports.begin(),
            [](const Import& a,const Import& b){return a.alias==b.alias && a.path==b.path;});
    if(!imports_equal)
        add(r,EvolutionKind::import_metadata_changed,"","imports","Ordered source import metadata changed",
            old_imports.empty()?nullptr:&old_imports.front().location,
            new_imports.empty()?nullptr:&new_imports.front().location,Compatibility::unknown);
    compare_applications(r,"","file",old_document.annotations,new_document.annotations,
        old_document.annotations.empty()?nullptr:&old_document.annotations.front().location,
        new_document.annotations.empty()?nullptr:&new_document.annotations.front().location);
    compare_annotation_declarations(old_document,new_document,r); DeclMap a,b; collect(old_document.declarations,"",a); collect(new_document.declarations,"",b);
    for(auto& [n,d]:a){auto it=b.find(n);if(it==b.end())add(r,EvolutionKind::declaration_removed,n,n,"Declaration removed",&d->location,nullptr,Compatibility::incompatible);else compare_decl(n,*d,*it->second,r);}
    for(auto& [n,d]:b)if(!a.contains(n))add(r,EvolutionKind::declaration_added,n,n,"Declaration added",nullptr,&d->location,Compatibility::compatible);
    return r;
}
} // namespace cx::model::capnp::schema
