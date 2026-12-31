// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_values.hpp"
namespace cx::cps {
struct SearchWork {
    std::size_t roots=0,directory_probes=0,directory_entries=0,candidate_probes=0,candidates=0;
};
Result<std::vector<Path>> find_candidates(const string& name,const SearchOptions&,Limits,SearchWork&);
}
