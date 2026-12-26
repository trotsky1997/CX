// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
namespace cx::cps {
struct SearchWork {
    std::size_t roots=0,directory_probes=0,directory_entries=0,candidate_probes=0,candidates=0;
};
inline Json search_work_json(const SearchWork& w) {
    return {{"roots",w.roots},{"directoryProbes",w.directory_probes},{"directoryEntries",w.directory_entries},
            {"candidateProbes",w.candidate_probes},{"candidates",w.candidates}};
}
Result<std::vector<Path>> find_candidates(const string& name,const SearchOptions&,Limits,SearchWork&);
}
