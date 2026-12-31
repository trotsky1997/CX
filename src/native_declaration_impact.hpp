// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_production_facts.hpp"

namespace cx::definition_impact {
namespace declaration_detail {

// An explanation accompanies a whole-unit fallback. It can never authorize
// a cache hit. Each row points into one of the caller's live impact reports.
using Rows = std::map<string,const Json*>;
struct Index {
    Rows records, functions, instances, calls, families;
    const Json* target(const string& id) const {
        auto actual=instances.find(id);
        if(actual!=instances.end() && actual->second->at("kind")!="function")return nullptr;
        auto fn=functions.find(actual==instances.end()?id:actual->second->at("primary").get<string>());
        return fn==functions.end()?nullptr:fn->second;
    }
};

inline bool word(const Json& x) {
    return native_fact_text(x) && x.get_ref<const string&>().size()<=8192 &&
           x.get_ref<const string&>().find('\0')==string::npos;
}
inline bool digest(const Json& x) {
    if(!word(x)||x.get_ref<const string&>().size()!=64)return false;
    for(char c:x.get_ref<const string&>())if(!(c>='0'&&c<='9')&&!(c>='a'&&c<='f'))return false;
    return true;
}
inline bool count(const Json& x,std::size_t limit) {
    return x.is_number_unsigned()&&x.get<std::uint64_t>()<=limit;
}

// CXC hashes these scalar keys in wire order, not the JSON object's key order.
inline bool layout(const Json& r) {
    if(!digest(r.at("layoutHash"))||!native_fact_coordinate(r.at("size"))||
       !native_fact_coordinate(r.at("alignment"))||!r.at("union").is_boolean()||
       !r.at("pack").is_number_unsigned()||!r.at("alignmentRequest").is_number_unsigned()||
       !r.at("packed").is_boolean()||!r.at("fields").is_array()||r.at("fields").size()>128)return false;
    string data="layout-v1:";
    for(const auto* k:{"size","alignment","union","pack","alignmentRequest","packed"})
        data+="\""+string(k)+"\":"+r.at(k).dump()+",";
    data+="\"fields\":[";
    bool comma=false;
    for(const auto& f:r.at("fields")) {
        if(!word(f.at("name"))||!word(f.at("type"))||!f.at("offsetBits").is_number_unsigned()||
           !(f.at("widthBits").is_null()||f.at("widthBits").is_number_unsigned())||
           !f.at("packed").is_boolean()||!f.at("alignmentRequest").is_number_unsigned()||
           !f.at("mutable").is_boolean()||!f.at("overlapping").is_boolean()||f.size()!=9||
           (f.at("access")!="public"&&f.at("access")!="private"&&f.at("access")!="protected"))return false;
        if(comma)data+=',';
        data+='{';
        for(const auto* k:{"name","type","access","offsetBits","widthBits","packed","alignmentRequest","mutable","overlapping"})
            data+="\""+string(k)+"\":"+f.at(k).dump()+",";
        data.back()='}';
        if(data.size()>524288)return false;
        comma=true;
    }
    return r.at("layoutHash")==hash(data+"]");
}

inline string family(const Json& row) {
    if(row.contains("familyIdentity"))return row.at("familyIdentity").get<string>();
    if(row.contains("templateHead"))return row.at("name").get<string>()+":"+row.at("templateHead").get<string>();
    return {};
}

// Canonical parameter keys contain no function types. Ignore the commas
// inside template arguments when counting the parameters at outer depth.
inline std::size_t arity(const Json& row) {
    const auto& key=row.at("signature").get_ref<const string&>();
    const auto first=row.at("name").get_ref<const string&>().size()+1;
    unsigned depth=0;
    std::size_t n=first+1<key.size()?1:0;
    for(auto i=first;i+1<key.size();++i) {
        if(key[i]=='<')++depth;
        if(key[i]=='>'){if(!depth)return 33;--depth;}
        if(!depth&&key[i]==',')++n;
    }
    return depth?33:n;
}

inline bool declaration(const Json& row,bool fn,Index& index) {
    if(!native_fact_coordinate(row.at("line"))||!native_fact_coordinate(row.at("column"))||
       !word(row.at("name"))||!row.at("name").get_ref<const string&>().starts_with("::"))return false;
    const auto name=row.at("name").get<string>();
    if(!fn&&row.at("kind")=="class") {
        if(row.size()!=13||!layout(row))return false;
        if(name.find('<')==string::npos)return row.at("identity")==hash("class-v1:"+name);
        const auto spec=index.instances.find(row.at("identity").get<string>());
        return spec!=index.instances.end()&&spec->second->at("kind")=="class";
    }
    if(row.size()!=(fn?10:7)||(!fn&&row.at("kind")!="class-template")||!row.at("templateHead").is_string()||
       (!row.at("constraintHash").is_null()&&!digest(row.at("constraintHash"))))return false;
    const auto& shape=row.at("templateHead").get_ref<const string&>();
    if(shape.size()>4096)return false;
    const auto constraint=row.at("constraintHash").is_null()?string{}:row.at("constraintHash").get<string>();
    if(fn) {
        if(!word(row.at("signature"))||!word(row.at("result"))||!row.at("defaults").is_array()||
           row.at("defaults").size()>32)return false;
        const auto sig=row.at("signature").get<string>();
        if(!sig.starts_with(name+"(")||!sig.ends_with(")")||
           row.at("familyIdentity")!=hash("family-v1:"+shape+":"+sig)||
           row.at("identity")!=hash("function-v1:"+shape+":"+sig+":"+constraint))return false;
        const auto params=arity(row);
        if(params>32||params<row.at("defaults").size())return false;
        std::size_t prev=params-row.at("defaults").size();
        for(const auto& arg:row.at("defaults")) {
            if(arg.size()!=4||!native_fact_coordinate(arg.at("line"))||!native_fact_coordinate(arg.at("column"))||
               !count(arg.at("index"),31)||!digest(arg.at("expressionHash"))||arg.at("index")!=prev)return false;
            prev=arg.at("index").get<std::size_t>()+1;
        }
    } else if(row.at("identity")!=hash("class-template-v1:"+name+":"+shape+":"+constraint))return false;
    auto entry=index.families.emplace(family(row),&row);
    if(!entry.second)entry.first->second=nullptr; // ambiguous family: report removals and additions
    return true;
}

inline bool load(const Json& data,Index& index) {
    const auto& w=data.at("work");
    if(!count(w.at("nodes"),16384)||!count(w.at("bindings"),4096)||!count(w.at("maxDepth"),32)||
       !count(w.at("rowBytes"),524288)||!count(w.at("rows"),512))return false;
    std::size_t rows=0,fields=0;
    auto collect=[&](const Json& entries,Rows& dest){
        if(!entries.is_array()||entries.size()>512-rows)return false;
        rows+=entries.size();
        for(const auto& r:entries)
            if(!digest(r.at("identity"))||!dest.emplace(r.at("identity").get<string>(),&r).second)return false;
        return true;
    };
    if(!collect(data.at("records"),index.records)||!collect(data.at("functions"),index.functions)||
       !collect(data.at("instances"),index.instances)||!collect(data.at("calls"),index.calls)||
       w.at("rows")!=rows)return false;
    for(const auto& r:data.at("records")) {
        if(!declaration(r,false,index))return false;
        if(r.at("kind")=="class")fields+=r.at("fields").size();
    }
    if(!count(w.at("fields"),65536)||w.at("fields")!=fields)return false;
    for(const auto& r:data.at("functions"))if(!declaration(r,true,index))return false;
    for(const auto& r:data.at("instances")) {
        if(r.size()!=4||!digest(r.at("primary"))||!word(r.at("arguments")))return false;
        const auto id=r.at("primary").get<string>(),args=r.at("arguments").get<string>();
        const bool fn=r.at("kind")=="function";
        if((!fn&&r.at("kind")!="class")||!args.starts_with("<")||!args.ends_with(">")||
           r.at("identity")!=hash(string(fn?"function":"class")+"-instance-v1:"+id+":"+args))return false;
        const auto& origin=*(fn?index.functions:index.records).at(id);
        if(!word(origin.at("templateHead")))return false;
        if(!fn&&index.records.at(r.at("identity").get<string>())->at("name")!=origin.at("name").get<string>()+args)
            return false;
    }
    for(const auto& r:data.at("calls")) {
        if(r.size()!=7||!digest(r.at("caller"))||!index.functions.contains(r.at("caller").get<string>())||
           !digest(r.at("callee"))||!count(r.at("writtenArguments"),32)||!r.at("usedDefaults").is_array()||
           !native_fact_coordinate(r.at("line"))||!native_fact_coordinate(r.at("column")))return false;
        const auto* fn=index.target(r.at("callee").get<string>());
        if(!fn||r.at("usedDefaults").size()+r.at("writtenArguments").get<std::size_t>()!=arity(*fn))return false;
        for(const auto& actual:r.at("usedDefaults"))if(!count(actual.at("index"),31))return false;
        Json expected=Json::array();
        for(const auto& def:fn->at("defaults"))if(def.at("index")>=r.at("writtenArguments"))
            expected.push_back({{"index",def.at("index")},{"expressionHash",def.at("expressionHash")}});
        if(r.at("usedDefaults")!=expected)return false;
    }
    // Key order changes on parsing, but the compact byte extent does not.
    std::size_t bytes=0;
    for(const auto* k:{"records","functions","instances","calls"}) {
        const auto& array=data.at(k);
        if(!array.empty())bytes+=array.size()-1;
        for(const auto& row:array)if((bytes+=row.dump().size())>524288)return false;
    }
    return w.at("rowBytes")==bytes;
}

inline Json defaults(const Json& row) {
    Json values=Json::array();
    for(const auto& d:row.at("defaults"))
        values.push_back({{"index",d.at("index")},{"expressionHash",d.at("expressionHash")}});
    return values;
}
inline const Json* peer(const Rows& candidates,const Index& old,const Index& now,const Json& row) {
    const auto it=candidates.find(row.at("identity").get<string>());
    if(it!=candidates.end())return it->second;
    const auto key=family(row);
    if(key.empty()||!now.families.at(key))return nullptr;
    const auto match=old.families.find(key);
    return match==old.families.end()?nullptr:match->second;
}
struct Changes {
    Json list=Json::array();
    std::size_t bytes=0;
    bool invalid=false;
    bool add(Json change) {
        if(list.size()>=256||(bytes+=change.dump().size())>256*1024)return false;
        list.push_back(std::move(change));
        return true;
    }
    bool membership(const string& reason,const Json& row) {
        Json change={{"kind",reason},{"identity",row.at("identity")}};
        for(const auto* key:{"name","primary","arguments","caller","callee"})
            if(row.contains(key))change[key]=row.at(key);
        return add(std::move(change));
    }
    bool diff(const Index& now,const Index& old,const Rows& current,const Rows& previous,const string& group) {
        for(const auto& [id,r]:previous)if(!peer(current,now,old,*r))
            if(!membership(group+"-removed",*r))return false;
        for(const auto& [id,r]:current) {
            const Json* prior=peer(previous,old,now,*r);
            if(!prior) {
                if(!membership(group+"-added",*r))return false;
                continue;
            }
            const auto& a=*prior;
            const auto& b=*r;
            if(b.contains("constraintHash")&&a.at("constraintHash")!=b.at("constraintHash"))
                if(!add({{"kind","constraint"},{"name",b.at("name")},{"identity",id},
                         {"previousIdentity",a.at("identity")},{"before",a.at("constraintHash")},{"after",b.at("constraintHash")}}))return false;
            if(group=="function") {
                if(a.at("result")!=b.at("result")&&!add({{"kind","result"},{"name",b.at("name")},{"identity",id}}))
                    return false;
                if(defaults(a)!=defaults(b)&&!add({{"kind","default-argument"},{"name",b.at("name")},{"identity",id},
                    {"before",defaults(a)},{"after",defaults(b)}}))return false;
            } else if(group=="record"&&b.contains("layoutHash")&&a.at("layoutHash")!=b.at("layoutHash")) {
                const auto& was=a.at("fields");
                const auto& is=b.at("fields");
                Json fields=Json::array();
                for(std::size_t i=0;i<was.size()||i<is.size();++i) {
                    if(i<was.size()&&i<is.size()&&was.at(i)==is.at(i))continue;
                    fields.push_back({{"index",i},{"before",i<was.size()?was.at(i):Json(nullptr)},
                                      {"after",i<is.size()?is.at(i):Json(nullptr)}});
                }
                if(!add({{"kind","layout"},{"identity",id},{"name",b.at("name")},{"fields",std::move(fields)},
                         {"beforeSize",a.at("size")},{"afterSize",b.at("size")},
                         {"beforeAlignment",a.at("alignment")},{"afterAlignment",b.at("alignment")}}))return false;
            } else if(group=="call") {
                if(a.at("caller")!=b.at("caller")){invalid=true;return false;}
                if(a.at("callee")!=b.at("callee")&&!add({{"kind","call-binding"},{"identity",id},
                   {"caller",b.at("caller")},{"before",a.at("callee")},{"after",b.at("callee")}}))return false;
                // Only the defaults actually consumed by this specific call.
                if(a.at("usedDefaults")!=b.at("usedDefaults")&&!add({{"kind","default-use"},{"identity",id},
                   {"caller",b.at("caller")},{"callee",b.at("callee")},{"line",b.at("line")},{"column",b.at("column")},
                   {"before",a.at("usedDefaults")},{"after",b.at("usedDefaults")}}))return false;
            }
        }
        return true;
    }
};

inline Json result(const string& reason) {
    return {{"scope","main-file"},{"reason",reason},{"reusable",false},{"truncated",false},
            {"unknown",Json::array()},{"changes",Json::array()}};
}
inline string read(const Json& root,Index& index,Json& out) {
    if(!word(root.at("source"))||root.at("schema")!="cxc.native-impact-facts.v1"||root.at("scope")!="ordinary-tu-v1"||
       root.at("accepted")!=true||root.at("safety")!="ordinary-native"||root.at("target")!="linux-x64"||
       root.at("frontend")!="CXCfronted"||!native_fact_coordinate(root.at("cxxEdition"))||
       !root.contains("declarationObservations"))return "unsupported-observation";
    const auto& d=root.at("declarationObservations");
    if(d.at("schema")!="cxc.native-observed-declarations.v1"||d.at("scope")!="main-file"||d.at("reusable")!=false)
        return "unsupported-observation";
    const auto& why=d.at("unknown");
    if(!root.at("work").at("truncated").is_boolean()||!d.at("truncated").is_boolean()||
       !why.is_array()||why.size()>64)return "invalid-observation";
    for(const auto& item:why)if(!word(item)||item.get_ref<const string&>().size()>128)return "invalid-observation";
    out["unknown"]=why;
    if(d.at("truncated")==true||root.at("work").at("truncated")==true) {
        out["truncated"]=true;
        return "observation-budget";
    }
    if(!why.empty())return "unknown-observation";
    if(!load(d,index))return "invalid-observation";
    return {};
}
} // namespace declaration_detail

// The incremental cache separately binds the source, action and toolchain.
inline Json declarations(const Json& after,const std::optional<Json>& before) {
    using namespace declaration_detail;
    auto out=result("no-compatible-history");
    try {
        Index now,old;
        for(bool current:{true,false}) {
            if(!current&&!before)return out;
            const auto reason=declaration_detail::read(current?after:*before,current?now:old,out);
            if(!reason.empty()) {
                out["reason"]=reason;
                out["side"]=current?"current":"previous";
                return out;
            }
        }
        if(after.at("cxxEdition")!=before->at("cxxEdition"))return result("incompatible-context");
        Changes delta;
        if(!delta.diff(now,old,now.records,old.records,"record")||
           !delta.diff(now,old,now.functions,old.functions,"function")||
           !delta.diff(now,old,now.instances,old.instances,"instance")||
           !delta.diff(now,old,now.calls,old.calls,"call")) {
            if(delta.invalid)return result("invalid-observation");
            out["reason"]="comparison-budget";
            out["truncated"]=true;
            return out;
        }
        out["reason"]=delta.list.empty()?"no-observed-change":"observed-change";
        out["changes"]=std::move(delta.list);
        return out;
    }catch(const std::exception&){return result("invalid-observation");}
}
} // namespace cx::definition_impact
