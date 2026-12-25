// SPDX-License-Identifier: Apache-2.0
#include "cps_dependency_graph.hpp"
namespace cx::cps {
Result<Json> dependency_graph(const std::vector<Package>& packages,const Strings& roots,const ResolveOptions& options){
    auto observed=options;
    observed.observe_graph=true;
    auto result=resolve(packages,roots,observed);
    if(!result)return std::unexpected(result.error());
    return std::move(result->graph);
}
}
