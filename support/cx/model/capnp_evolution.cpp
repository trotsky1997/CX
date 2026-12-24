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
std::string type_text(const Type& t) { std::string s=t.name; if(!t.arguments.empty()){s+="("; for(std::size_t i=0;i<t.arguments.size();++i){if(i)s+=", ";s+=type_text(t.arguments[i]);} s+=")";} return s; }
void compare_decl(const std::string& name,const Declaration& a,const Declaration& b,EvolutionReport& r) {
    if(a.kind!=b.kind){add(r,EvolutionKind::declaration_kind_changed,name,name,"Declaration kind changed",&a.location,&b.location,Compatibility::incompatible);return;}
    if(a.kind==Kind::structure) {
        std::map<unsigned,const Field*> x,y; for(auto& f:a.fields)x[f.ordinal]=&f; for(auto& f:b.fields)y[f.ordinal]=&f;
        for(auto [ord,f]:x){auto it=y.find(ord); if(it==y.end()){add(r,EvolutionKind::field_removed,name,f->name,"Field ordinal removed",&f->location,nullptr,Compatibility::incompatible);continue;} auto g=it->second;
            if(f->name!=g->name)add(r,EvolutionKind::field_renamed,name,f->name+" -> "+g->name,"Field name changed at the same ordinal",&f->location,&g->location,Compatibility::unknown);
            if(type_text(f->type)!=type_text(g->type))add(r,EvolutionKind::field_type_changed,name,g->name,"Field type changed",&f->location,&g->location,Compatibility::incompatible);
            if(f->default_expression!=g->default_expression)add(r,EvolutionKind::field_default_changed,name,g->name,"Field default expression changed",&f->location,&g->location,Compatibility::incompatible);
            if(f->union_member!=g->union_member)add(r,EvolutionKind::field_union_membership_changed,name,g->name,"Union membership changed",&f->location,&g->location,Compatibility::incompatible);
        }
        for(auto [ord,f]:y)if(!x.contains(ord))add(r,EvolutionKind::field_added,name,f->name,"Field ordinal added",nullptr,&f->location,Compatibility::compatible);
    } else {
        std::map<unsigned,const Enumerator*> x,y; for(auto& e:a.enumerators)x[e.ordinal]=&e; for(auto& e:b.enumerators)y[e.ordinal]=&e;
        for(auto [ord,e]:x){auto it=y.find(ord);if(it==y.end()){add(r,EvolutionKind::enumerator_removed,name,e->name,"Enumerator ordinal removed",&e->location,nullptr,Compatibility::incompatible);continue;}auto n=it->second;if(e->name!=n->name)add(r,EvolutionKind::enumerator_renamed,name,e->name+" -> "+n->name,"Enumerator name changed at the same ordinal",&e->location,&n->location,Compatibility::unknown);}
        for(auto [ord,e]:y)if(!x.contains(ord))add(r,EvolutionKind::enumerator_added,name,e->name,"Enumerator ordinal added",nullptr,&e->location,Compatibility::compatible);
    }
}
}
EvolutionReport compare(const Document& old_document,const Document& new_document) {
    EvolutionReport r; DeclMap a,b; collect(old_document.declarations,"",a); collect(new_document.declarations,"",b);
    for(auto& [n,d]:a){auto it=b.find(n);if(it==b.end())add(r,EvolutionKind::declaration_removed,n,n,"Declaration removed",&d->location,nullptr,Compatibility::incompatible);else compare_decl(n,*d,*it->second,r);}
    for(auto& [n,d]:b)if(!a.contains(n))add(r,EvolutionKind::declaration_added,n,n,"Declaration added",nullptr,&d->location,Compatibility::compatible);
    return r;
}
} // namespace cx::model::capnp::schema
