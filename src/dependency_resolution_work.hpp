// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
namespace cx::resolution {
inline constexpr uint64_t node_limit=4096, edge_limit=65536, depth_limit=128;
inline constexpr uint64_t solve_limit=16384, check_limit=1048576, copy_limit=2097152;
using Version=std::array<uint32_t,3>;
inline Version parse_version(const string& text) {
    Version result{};
    size_t first=0;
    for(size_t i=0;i<result.size();++i) {
        const size_t end=text.find('.',first);
        if((i<2)!=(end!=string::npos))fail("version","invalid version "+text);
        const size_t last=end==string::npos?text.size():end;
        if(first==last||(last-first>1&&text[first]=='0'))fail("version","invalid version "+text);
        const auto [tail,ec]=std::from_chars(text.data()+first,text.data()+last,result[i]);
        if(ec!=std::errc{}||tail!=text.data()+last)fail("version","invalid version "+text);
        first=last+1;
    }
    return result;
}
inline bool satisfies_version(const string& actual,const string& constraint) {
    const auto got=parse_version(actual);
    const bool caret=constraint.starts_with('^');
    const auto need=parse_version(caret?constraint.substr(1):constraint);
    if(!caret)return got==need;
    if(got<need||got[0]!=need[0])return false;
    if(need[0])return true;
    if(got[1]!=need[1])return false;
    return need[1]||got[2]==need[2];
}
struct Work {
    uint64_t gatheredNodes=0,gatherReuses=0,gatherEdges=0,visitedNodes=0,visitReuses=0,
        dependencyEdges=0,visitEdgesExamined=0,configRequests=0,configReuses=0,constraintChecks=0,
        constraintOccurrences=0,constraintCopies=0,solveCalls=0,solveBindingsExamined=0,
        candidateChecks=0,backtracks=0,indexReads=0,indexBytes=0,indexReleaseChecks=0,
        indexDependencyChecks=0,indexBindingChecks=0,indexWalkVisits=0,mounts=0,mountReuses=0,maxDepth=0;
    const std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
    static void spend(uint64_t& counter,uint64_t amount,uint64_t limit,const char* label) {
        if(counter>limit||amount>limit-counter)
            fail("resolution-budget",string("dependency resolver ")+label+" budget exceeded ("+std::to_string(limit)+")");
        counter+=amount;
    }
    void depth(uint64_t value) {
        if(value>depth_limit)fail("resolution-budget","dependency resolver depth budget exceeded (128)");
        if(value>maxDepth)maxDepth=value;
    }
    bool matches(const string& actual,const string& request) {
        spend(constraintChecks,1,check_limit,"constraint check");
        return satisfies_version(actual,request);
    }
    Json report()const {
        const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-start).count();
        return {{"gatheredNodes",gatheredNodes},{"gatherReuses",gatherReuses},{"gatherEdges",gatherEdges},
            {"visitedNodes",visitedNodes},{"visitReuses",visitReuses},{"dependencyEdges",dependencyEdges},
            {"visitEdgesExamined",visitEdgesExamined},{"configRequests",configRequests},{"configReuses",configReuses},{"constraintChecks",constraintChecks},
            {"constraintOccurrences",constraintOccurrences},{"constraintCopies",constraintCopies},
            {"solveCalls",solveCalls},{"solveBindingsExamined",solveBindingsExamined},
            {"candidateChecks",candidateChecks},{"backtracks",backtracks},{"indexReads",indexReads},
            {"indexBytes",indexBytes},{"indexReleaseChecks",indexReleaseChecks},{"indexDependencyChecks",indexDependencyChecks},
            {"indexBindingChecks",indexBindingChecks},{"indexWalkVisits",indexWalkVisits},{"mounts",mounts},{"mountReuses",mountReuses},{"maxDepth",maxDepth},{"elapsedNs",uint64_t(ns)}};
    }
};
} // namespace cx::resolution
