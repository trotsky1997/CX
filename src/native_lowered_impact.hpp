// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <optional>
#include <string_view>

namespace cx::definition_impact {
namespace lowered_detail {

// Views and rows borrow from the two input documents for this comparison only.
using Symbol = std::string_view;
struct Node {
    const Json* old = nullptr;
    const Json* now = nullptr;
    std::vector<Symbol> callers;
    Symbol via;
};
using Symbols = std::map<Symbol,Node>;

inline Symbol symbol(const Json& value) {
    if(!value.is_string())return {};
    const auto& name=value.get_ref<const string&>();
    if(name.size()>1024)return {};
    for(unsigned char ch:name)if(ch<32||ch>126)return {};
    return {name.data(),name.size()};
}
inline bool sha(const Json& value) {
    const auto text=symbol(value);
    if(text.size()!=64)return false;
    for(char ch:text)if(!(ch>='0'&&ch<='9')&&!(ch>='a'&&ch<='f'))return false;
    return true;
}

inline string read(const Json& root,Symbols& graph,bool current,bool& indirect) {
    constexpr const char* invalid="invalid-lowered-definitions";
    if(!root.is_object())return invalid;
    if(!root.contains("loweredDefinitions"))return "missing-lowered-definitions";
    const auto& data=root.at("loweredDefinitions");
    if(data.size()!=6||data.at("schema")!="cxc.native-lowered-definitions.v1"||
       data.at("scope")!="pre-optimization-lowir"||data.at("reusable")!=false||
       !data.at("complete").is_boolean()||!data.at("functions").is_array())return invalid;
    const auto& functions=data.at("functions");
    const auto& why=data.at("reason");
    if(!data.at("complete").get<bool>()) {
        if(!functions.empty()||(why!="observation-budget"&&why!="unavailable-lowering"&&why!="ambiguous-symbol"))
            return invalid;
        return why.get<string>();
    }
    if(why!="observed"||functions.size()>12288)return invalid;
    std::size_t edges=0;
    Symbol previous;
    bool seen=false;
    for(const auto& row:functions) {
        const auto name=symbol(row.at("name"));
        const auto& callees=row.at("callees");
        const auto& count=row.at("indirectCalls");
        if(row.size()!=5||name.empty()||name<=previous||!sha(row.at("interfaceSha256"))||
           !sha(row.at("definitionSha256"))||!count.is_number_unsigned()||count.get<std::uint64_t>()>1048576||
           !callees.is_array()||callees.size()>32768-edges)return invalid;
        seen=seen||count.get<std::uint64_t>()!=0;
        edges+=callees.size();
        Symbol prior;
        for(const auto& value:callees) {
            const auto callee=symbol(value);
            if(callee.empty()||callee<=prior)return invalid;
            prior=callee;
        }
        auto& entry=graph[name];
        if(current)entry.now=&row;
        else entry.old=&row;
        previous=name;
    }
    indirect=indirect||seen;
    return {};
}

inline Json report(const string& reason,bool indirect) {
    return {{"scope","pre-optimization-lowir"},{"reusable",false},{"reason",reason},
            {"indirectCalls",indirect},{"changes",Json::array()},{"behavior",Json::array()}};
}

inline Json compare(Symbols& graph,bool indirect) {
    Json result=report("no-observed-change",indirect);
    auto& changes=result.at("changes");
    auto& behavior=result.at("behavior");
    std::vector<Symbol> queue;
    std::size_t budget=256*1024;
    // ASCII symbols can expand at most twofold as JSON. Publish either a
    // whole explanation or an explicit fallback, never a truncated traversal.
    const auto reserve=[&](std::size_t length) {
        const auto cost=64+2*length;
        if(cost>budget||changes.size()+behavior.size()>=1024)return false;
        budget-=cost;
        return true;
    };
    for(auto& [name,node]:graph) {
        const auto add=[&](const char* kind) {
            if(!reserve(name.size()))return false;
            changes.push_back({{"name",string(name)},{"kind",kind}});
            if(node.via.empty()){node.via=name;queue.push_back(name);}
            return true;
        };
        if(!node.old||!node.now) {
            if(!add(node.old?"removed":"added"))return report("comparison-budget",indirect);
        } else {
            const auto& a=*node.old;
            const auto& b=*node.now;
            if((a.at("interfaceSha256")!=b.at("interfaceSha256")&&!add("interface"))||
               (a.at("definitionSha256")!=b.at("definitionSha256")&&!add("definition"))||
               ((a.at("callees")!=b.at("callees")||a.at("indirectCalls")!=b.at("indirectCalls"))&&!add("calls")))
                return report("comparison-budget",indirect);
        }
        // An external symbol in one generation may have a definition in
        // the other. A symbol absent from both contributes no local seed.
        for(const auto* row:{node.old,node.now})if(row)
            for(const auto& target:row->at("callees")) {
                auto callee=graph.find(symbol(target));
                if(callee!=graph.end())callee->second.callers.push_back(name);
            }
    }
    if(queue.empty())return result;
    result["reason"]="observed-change";
    for(std::size_t i=0;i<queue.size();++i) {
        const auto via=queue[i];
        for(const auto caller:graph.at(via).callers) {
            auto& node=graph.at(caller);
            if(node.via.empty()){node.via=via;queue.push_back(caller);}
        }
    }
    for(const auto& [name,node]:graph)if(node.now&&!node.via.empty()) {
        if(!reserve(name.size()+node.via.size()))return report("comparison-budget",indirect);
        behavior.push_back({{"name",string(name)},{"via",string(node.via)}});
    }
    return result;
}
} // namespace lowered_detail

// The owning action validates and binds the enclosing impact reports. LowIR
// observations alone never establish source-level semantic equivalence.
inline Json lowered(const Json& after,const std::optional<Json>& before) {
    lowered_detail::Symbols graph;
    bool indirect=false;
    try {
        for(bool current:{true,false}) {
            if(!current&&!before)return lowered_detail::report("no-compatible-history",indirect);
            auto reason=lowered_detail::read(current?after:*before,graph,current,indirect);
            if(!reason.empty()) {
                auto failure=lowered_detail::report(reason,indirect);
                failure["side"]=current?"current":"previous";
                return failure;
            }
        }
        return lowered_detail::compare(graph,indirect);
    }catch(const std::exception&){
        return lowered_detail::report("invalid-lowered-definitions",indirect);
    }
}

} // namespace cx::definition_impact
