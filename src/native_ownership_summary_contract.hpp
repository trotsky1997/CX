// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx::detail {
// Existing CXC native-interprocedural-ownership-v1 receipt relations.
// This is a presentation/provenance contract, not a second body checker.
struct OwnershipFunctionIdentity {std::uint64_t symbol;std::uint32_t unit;};
inline void ownership_sift(std::vector<OwnershipFunctionIdentity>& rows,std::size_t root,std::size_t end){
    while(root<end/2){
        std::size_t child=root*2+1;
        if(child+1<end&&rows[child].symbol<rows[child+1].symbol)++child;
        if(rows[root].symbol>=rows[child].symbol)break;
        const auto tmp=rows[root];rows[root]=rows[child];rows[child]=tmp;root=child;
    }
}
inline void ownership_order(std::vector<OwnershipFunctionIdentity>& rows){
    for(std::size_t i=rows.size()/2;i>0;--i)ownership_sift(rows,i-1,rows.size());
    for(std::size_t i=rows.size();i>1;--i){
        const auto tmp=rows[0];rows[0]=rows[i-1];rows[i-1]=tmp;ownership_sift(rows,0,i-1);
    }
}
inline std::size_t ownership_find(const std::vector<OwnershipFunctionIdentity>& rows,std::uint64_t symbol){
    std::size_t lo=0,hi=rows.size();
    while(lo<hi){const auto mid=lo+(hi-lo)/2;if(rows[mid].symbol<symbol)lo=mid+1;else hi=mid;}
    return lo<rows.size()&&rows[lo].symbol==symbol?lo:rows.size();
}
struct OwnershipIncomingEdge {std::uint32_t caller,next;};

template<class R>
bool native_ownership_summary_contract(const R& report,typename R::Node r,
    const R& safety,typename R::Node s,const std::vector<std::string>& sources,
    int edition,std::string_view object,std::uint64_t bytes){
    if(bytes==0||sources.size()<2||sources.size()>32||edition<0)return false;
    const auto eq=[&](typename R::Node row,const char* key,std::string_view value){return report.text_is(report.field(row,key),value);};
    const auto get=[&](typename R::Node row,const char* key,std::uint64_t& v){return report.unsigned_integer(report.field(row,key),v);};
    const auto count=[&](typename R::Node row,const char* key,std::uint64_t expected){std::uint64_t v=0;return get(row,key,v)&&v==expected;};
    bool accepted=false;
    if(!report.object(r)||!eq(r,"schema","cxc.native-ownership-facts.v1")||
       !eq(r,"scope","native-interprocedural-ownership-v1")||
       !report.boolean(report.field(r,"accepted"),accepted)||!accepted||
       !eq(r,"target","linux-x64")||!eq(r,"bodySafety","proved-closed-source")||
       !eq(r,"object",object)||!count(r,"cxxEdition",static_cast<std::uint64_t>(edition))||
       !count(r,"objectBytes",bytes))return false;
    const auto source_rows=report.field(r,"sources");
    if(!report.array(source_rows)||report.size(source_rows)!=sources.size())return false;
    for(std::size_t i=0;i<sources.size();++i)
        if(!report.text_is(report.child(source_rows,i),std::string_view(sources[i].data(),sources[i].size())))return false;
    const auto policy=safety.field(s,"policy"),strict=safety.field(s,"summary");
    const auto safe_count=[&](typename R::Node row,const char* key,std::uint64_t expected){
        std::uint64_t v=0;return safety.unsigned_integer(safety.field(row,key),v)&&v==expected;
    };
    if(!safety.object(s)||!safe_count(policy,"cxxEdition",static_cast<std::uint64_t>(edition))||
       !safety.boolean(safety.field(strict,"accepted"),accepted)||!accepted||
       !safe_count(strict,"objectBytes",bytes))return false;
    const auto work=report.field(r,"work"),functions=report.field(r,"functions"),edges=report.field(r,"edges");
    for(const auto* key:{"translationUnits","functions","edges","crossUnitEdges","summaryBuilds","summaryReuses",
                         "borrowParameterChecks","borrowArgumentChecks","borrowForwardChecks","borrowReadChecks"}){
        std::uint64_t value=0;if(!get(work,key,value))return false;
    }
    if(!report.array(functions)||!report.array(edges))return false;
    const auto n=report.size(functions),m=report.size(edges);
    // Bounds are the actual CXC live summary limits, not fabricated
    // reports or inferred body safety.
    if(!n||n>4096||m>65536||!count(work,"translationUnits",sources.size())||
       !count(work,"functions",n)||!count(work,"edges",m)||!count(work,"summaryBuilds",n)||!count(work,"summaryReuses",m)||
       !safe_count(strict,"functions",n)||!safe_count(strict,"sourceFunctionsChecked",n)||!safe_count(strict,"constantOnlyFunctions",0))return false;
    std::vector<OwnershipFunctionIdentity> rows;rows.reserve(n);
    for(std::size_t i=0;i<n;++i){
        const auto fn=report.child(functions,i),parameters=report.field(fn,"parameters");
        std::uint64_t symbol=0,unit=0,result=0;bool nothrow=false;
        if(!get(fn,"symbolId",symbol)||!get(fn,"unitIndex",unit)||unit>=sources.size()||
           !report.nonempty(report.field(fn,"name"))||!get(fn,"result",result)||result>3||
           !report.array(parameters)||report.size(parameters)>64||!report.boolean(report.field(fn,"noexcept"),nothrow))return false;
        for(std::size_t j=0;j<report.size(parameters);++j){
            std::uint64_t tag=0;
            if(!report.unsigned_integer(report.child(parameters,j),tag)||tag==0||tag==4||tag>7)return false;
        }
        rows.push_back(OwnershipFunctionIdentity{symbol,static_cast<std::uint32_t>(unit)});
    }
    ownership_order(rows);
    for(std::size_t i=1;i<n;++i)if(rows[i-1].symbol==rows[i].symbol)return false;
    // Kahn cycle detection on actual edges. Parallel calls remain
    // counted and are decremented once each; this is equivalent to
    // collapsing identical endpoints for cycle detection only.
    constexpr std::uint32_t none=~std::uint32_t{0};
    std::vector<std::uint32_t> heads,pending,ready;
    heads.reserve(n);pending.reserve(n);ready.reserve(n);
    for(std::size_t i=0;i<n;++i){heads.push_back(none);pending.push_back(0);}
    std::vector<OwnershipIncomingEdge> incoming;incoming.reserve(m);
    std::uint64_t cross=0;
    for(std::size_t i=0;i<m;++i){
        const auto edge=report.child(edges,i);std::uint64_t caller=0,callee=0;
        if(!get(edge,"caller",caller)||!get(edge,"callee",callee))return false;
        const auto a=ownership_find(rows,caller),b=ownership_find(rows,callee);
        if(a==n||b==n||rows[b].unit>rows[a].unit)return false;
        if(rows[a].unit!=rows[b].unit)++cross;
        incoming.push_back(OwnershipIncomingEdge{static_cast<std::uint32_t>(a),heads[b]});
        heads[b]=static_cast<std::uint32_t>(i);++pending[a];
    }
    if(!count(work,"crossUnitEdges",cross))return false;
    for(std::size_t i=0;i<n;++i)if(!pending[i])ready.push_back(static_cast<std::uint32_t>(i));
    for(std::size_t i=0;i<ready.size();++i)
        for(auto edge=heads[ready[i]];edge!=none;edge=incoming[edge].next){
            const auto caller=incoming[edge].caller;
            if(!pending[caller])return false;
            if(!--pending[caller])ready.push_back(caller);
        }
    return ready.size()==n;
}
} // namespace cx::detail
