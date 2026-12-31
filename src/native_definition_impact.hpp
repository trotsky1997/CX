// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_production_facts.hpp"

namespace cx::definition_impact {

// A definition ID is local to just one compiler invocation. Only the
// canonical C++ identity and call path can be compared across generations.
struct Graph {
    // Both source documents outlive the comparison. Keep a view of each
    // original row to avoid copying candidate arrays and nested call data.
    std::map<string,const Json*> definitions,calls;
    std::map<string,string> families;
    std::map<string,std::set<string>> members;
    std::map<string,std::set<string>> callers;
};

inline bool fingerprint(const Json& value) {
    if(!value.is_string())return false;
    const auto& text=value.get_ref<const string&>();
    if(text.size()!=64)return false;
    for(const char ch:text)
        if(!((ch>='0'&&ch<='9')||(ch>='a'&&ch<='f')))return false;
    return true;
}

inline bool text(const Json& field) {
    return native_fact_text(field) && field.get_ref<const string&>().size()<=2048 &&
           field.get_ref<const string&>().find('\0')==string::npos;
}

inline bool call_path(const string& caller,const string& id) {
    const auto prefix=caller+"#return";
    if(!id.starts_with(prefix))return false;
    auto tail=std::string_view(id).substr(prefix.size());
    unsigned depth=0;
    while(!tail.empty()) {
        if(++depth>64||tail.front()!='.')return false;
        tail.remove_prefix(1);
        const auto end=tail.find('.');
        const auto part=tail.substr(0,end);
        if(part.starts_with("arg")) {
            const auto index=part.substr(3);
            if(index.empty()||index.size()>2||(index.size()>1&&index.front()=='0'))return false;
            unsigned value=0;
            for(const auto digit:index) {
                if(digit<'0'||digit>'9')return false;
                value=value*10+static_cast<unsigned>(digit-'0');
            }
            if(value>=32)return false;
        } else if(part!="operand"&&part!="lhs"&&part!="rhs"&&part!="condition"&&part!="then"&&part!="else")
            return false;
        tail.remove_prefix(part.size());
    }
    return true;
}

inline bool load(const Json& report,Graph& graph) {
    const auto& facts=report.at("definitionFacts");
    if(facts.at("schema")!="cxc.native-definition-facts.v1" ||
       facts.at("scope")!="ordinary-scalar-functions-v1" || facts.at("complete")!=true ||
       facts.at("fallbackReasons")!=Json::array() || !facts.at("definitions").is_array() ||
       facts.at("definitions").empty() || facts.at("definitions").size()>256 ||
       !facts.at("calls").is_array() || facts.at("calls").size()>512 ||
       !facts.at("overloadSets").is_array() || !report.at("entities").is_array() ||
       !report.at("work").at("directCalls").is_number_unsigned() ||
       facts.at("calls").size()!=report.at("work").at("directCalls"))return false;
    std::map<std::uint64_t,string> entities;
    for(const auto& entity:report.at("entities")) {
        if(entity.at("kind")!="function" || entity.at("defined")!=true)continue;
        if(!native_fact_coordinate(entity.at("id")) || !text(entity.at("name")) ||
           !entities.emplace(entity.at("id").get<std::uint64_t>(),entity.at("name").get<string>()).second)
            return false;
    }
    for(const auto& row:facts.at("definitions")) {
        if(!text(row.at("identity")) || !text(row.at("name")) ||
           !fingerprint(row.at("interfaceSha256")) || !fingerprint(row.at("implementationSha256")) ||
           !native_fact_coordinate(row.at("entityId")))return false;
        const auto name=row.at("name").get<string>();
        const auto id=row.at("identity").get<string>();
        const auto found=entities.find(row.at("entityId").get<std::uint64_t>());
        if(found==entities.end() || !name.starts_with("::") || !name.ends_with("::"+found->second) ||
           !id.starts_with(name+"(") || !id.ends_with(")") || !graph.definitions.emplace(id,&row).second)
            return false;
        graph.members[found->second].insert(id);
        entities.erase(found);
    }
    if(!entities.empty())return false;
    for(const auto& row:facts.at("overloadSets")) {
        if(!text(row.at("name")) || !row.at("members").is_array() || !fingerprint(row.at("sha256")))
            return false;
        const auto name=row.at("name").get<string>();
        if(!graph.members.contains(name))return false;
        string bytes="overloads-v1";
        const auto& members=graph.members.at(name);
        if(members.size()!=row.at("members").size())return false;
        std::size_t i=0;
        for(const auto& member:members) {
            if(row.at("members").at(i++)!=member)return false;
            bytes+="64:"+graph.definitions.at(member)->at("interfaceSha256").get<string>();
        }
        const auto digest=hash(bytes);
        if(digest!=row.at("sha256").get<string>() || !graph.families.emplace(name,digest).second)return false;
    }
    if(graph.families.size()!=graph.members.size())return false;
    for(const auto& row:facts.at("calls")) {
        for(const auto* key:{"identity","caller","callee","overloadSet","lookup"})
            if(!text(row.at(key)))return false;
        const auto caller=row.at("caller").get<string>();
        const auto callee=row.at("callee").get<string>();
        const auto id=row.at("identity").get<string>();
        const auto family=row.at("overloadSet").get<string>();
        const auto& lookup=row.at("lookup").get_ref<const string&>();
        if(!graph.definitions.contains(caller) || !graph.members.contains(family) ||
           (lookup!=family&&!lookup.ends_with("::"+family)) ||
           !call_path(caller,id) || !row.at("candidates").is_array() ||
           !row.at("argumentTypes").is_array() || !row.at("argumentCount").is_number_unsigned() ||
           row.at("argumentTypes").size()>32 || row.at("argumentTypes").size()!=row.at("argumentCount") ||
           !graph.calls.emplace(id,&row).second)return false;
        string previous;
        bool visible=false;
        for(const auto& candidate:row.at("candidates")) {
            if(!text(candidate))return false;
            const auto& key=candidate.get_ref<const string&>();
            if(key<=previous||!graph.members.at(family).contains(key))return false;
            previous=key;
            if(key==callee)visible=true;
        }
        if(!visible)return false;
        for(const auto& type:row.at("argumentTypes"))if(!text(type))return false;
        graph.callers[callee].insert(caller);
    }
    return true;
}

inline Json full(const string& reason) {
    return {{"scope","translation-unit"},{"reason",reason},{"recheck",Json::array()},
            {"behavior",Json::array()},{"removed",Json::array()}};
}

// Only propagate semantic invalidation through dependencies that can affect
// the selected binding or interface. Runtime changes can flow transitively
// through ordinary calls, including cycles and edges that just disappeared.
inline Json compare(const Json& after,const std::optional<Json>& before) {
    try {
        if(!after.contains("definitionFacts"))return full("missing-definition-facts");
        const auto& facts=after.at("definitionFacts");
        if(facts.at("complete")==false) {
            const auto& why=facts.at("fallbackReasons");
            if(why.is_array()&&!why.empty()&&text(why.at(0)))return full(why.at(0).get<string>());
            return full("unknown-dependency");
        }
        Graph current,old;
        if(!load(after,current))return full("invalid-definition-facts");
        if(!before)return full("no-compatible-history");
        if(!load(*before,old))return full("incomplete-history");
        std::map<string,std::set<string>> reasons;
        std::set<string> removed;
        for(const auto& [id,entry]:old.definitions)
            if(!current.definitions.contains(id))removed.insert(id);
        for(const auto& [id,entry]:current.definitions) {
            const auto prior=old.definitions.find(id);
            if(prior==old.definitions.end())reasons[id].insert("added");
            else {
                if(entry->at("interfaceSha256")!=prior->second->at("interfaceSha256"))
                    reasons[id].insert("interface");
                if(entry->at("implementationSha256")!=prior->second->at("implementationSha256"))
                    reasons[id].insert("implementation");
            }
        }
        for(const auto& [id,call]:old.calls) {
            const auto caller=call->at("caller").get<string>();
            if(current.definitions.contains(caller)&&!current.calls.contains(id))
                reasons[caller].insert("removed-call:"+id);
        }
        for(const auto& [id,call]:current.calls) {
            const auto caller=call->at("caller").get<string>();
            const auto family=call->at("overloadSet").get<string>();
            const auto prior=old.calls.find(id);
            if(prior==old.calls.end()||*prior->second!=*call)
                reasons[caller].insert("binding:"+id);
            if(!old.families.contains(family)||old.families.at(family)!=current.families.at(family))
                reasons[caller].insert("overloads:"+family);
        }
        Json checks=Json::array(),behavior=Json::array(),deleted=Json::array();
        std::map<string,string> causes;
        Strings queue;
        for(const auto& id:removed) {
            deleted.push_back(id);
            queue.push_back(id);
            causes.emplace(id,id);
        }
        for(const auto& [id,why]:reasons) {
            Json labels=Json::array();
            for(const auto& reason:why)labels.push_back(reason);
            checks.push_back({{"definition",id},{"reasons",labels}});
            queue.push_back(id);
            causes.emplace(id,id);
        }
        for(std::size_t i=0;i<queue.size();++i) {
            const auto callee=queue[i];
            for(const auto* graph:{&old,&current}) {
                const auto edges=graph->callers.find(callee);
                if(edges==graph->callers.end())continue;
                for(const auto& caller:edges->second)
                    if(causes.emplace(caller,callee).second)queue.push_back(caller);
            }
        }
        for(const auto& [id,from]:causes)
            if(current.definitions.contains(id))
                behavior.push_back({{"definition",id},{"via",from}});
        return {{"scope","definitions"},{"reason",causes.empty()?"no-observed-change":"observed-change"},
                {"recheck",std::move(checks)},{"removed",std::move(deleted)},{"behavior",std::move(behavior)}};
    }catch(const std::exception&){
        return full("malformed-observation");
    }
}

} // namespace cx::definition_impact
