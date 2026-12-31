// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
#include <chrono>
#else
#include <cx/native_platform_linux.hpp>
#endif
#include <cstdint>
#include <map>
namespace cx {
// Per-command bounded manifest observation, never a persistent cache.
// A read-only initial model may reuse its explicit snapshot. Mutation
// commands never enable this reuse.
struct ProjectModelWork {
    uint64_t ancestorProbes=0,manifestReads=0,manifestFiles=0,manifestBytes=0,manifestNodes=0,
        manifestReuses=0,packageEvaluations=0,packageCacheHits=0,workspaceAliases=0,
        aliasIdentityChecks=0,manifestDirectoryEntries=0,patternDirectories=0,patternEntries=0,
        patternCompiles=0,patternMatches=0,patternStepBudgetReserved=0;
    bool reuse=false;
    std::map<Path,Json> snapshots;
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
    std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
#else
    static unsigned long long now_ns() {
        unsigned long long result=0;
        if(!native::read_monotonic_ns(result))
            fail("project","monotonic clock read failed");
        return result;
    }
    unsigned long long start=now_ns();
#endif
    Json report()const {
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
        const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-start).count();
#else
        const auto end=now_ns();
        if(end<start)fail("project","monotonic clock moved backwards");
        const auto ns=end-start;
#endif
        return {{"ancestorProbes",ancestorProbes},{"manifestReads",manifestReads},
            {"manifestFiles",manifestFiles},{"manifestBytes",manifestBytes},{"manifestNodes",manifestNodes},
            {"manifestReuses",manifestReuses},{"packageEvaluations",packageEvaluations},{"packageCacheHits",packageCacheHits},
            {"workspaceAliases",workspaceAliases},{"aliasIdentityChecks",aliasIdentityChecks},
            {"manifestDirectoryEntries",manifestDirectoryEntries},{"patternDirectories",patternDirectories},
            {"patternEntries",patternEntries},{"patternCompiles",patternCompiles},{"patternMatches",patternMatches},
            {"patternStepBudgetReserved",patternStepBudgetReserved},{"elapsedNs",uint64_t(ns)}};
    }
};
inline thread_local ProjectModelWork* project_model_work=nullptr;
class ProjectModelScope {
    ProjectModelWork owned_;
    ProjectModelWork* previous_=project_model_work;
public:
    explicit ProjectModelScope(bool reuse=false) {
        if(!previous_) {owned_.reuse=reuse;project_model_work=&owned_;}
    }
    ProjectModelScope(const ProjectModelScope&)=delete;
    ~ProjectModelScope(){if(!previous_)project_model_work=nullptr;}
    ProjectModelWork& work(){return *project_model_work;}
    void finish_snapshot(){work().reuse=false;work().snapshots.clear();}
};
inline uint64_t project_model_count(uint64_t ProjectModelWork::*member,uint64_t amount,
                                    uint64_t limit,const string& reason) {
    if(!project_model_work)return 0;
    auto& count=project_model_work->*member;
    if(count>limit||amount>limit-count)fail("project-budget",reason);
    count+=amount;return count;
}
inline constexpr uint64_t project_manifest_bytes=32ull*1024*1024;
inline constexpr uint64_t project_manifest_files=128;
inline constexpr uint64_t project_manifest_nodes=262144;
inline constexpr uint64_t project_directory_entries=65536;
inline constexpr uint64_t project_alias_limit=4096;
inline constexpr uint64_t project_pattern_steps=2000000000ull;
}
