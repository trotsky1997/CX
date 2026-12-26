// SPDX-License-Identifier: Apache-2.0
#include "dependency_resolution_work.hpp"
#include <cassert>
#include <iostream>

int main() {
    using namespace cx;
    using namespace cx::resolution;
    // Exact and caret use the actual production bounded uint32 grammar.
    assert(satisfies_version("1.3.0","^1.2.0"));
    assert(!satisfies_version("2.0.0","^1.2.0"));
    assert(!satisfies_version("1.1.9","^1.2.0"));
    assert(satisfies_version("0.2.9","^0.2.3"));
    assert(!satisfies_version("0.3.0","^0.2.3"));
    assert(satisfies_version("0.0.3","^0.0.3"));
    assert(!satisfies_version("0.0.4","^0.0.3"));
    assert(satisfies_version("4294967295.0.0","4294967295.0.0"));
    assert(!satisfies_version("1.2.3","1.2.4"));
    for(const auto* invalid: {"1.2","1.2.3.4","01.2.3","1.2.3-beta",
                             "4294967296.0.0","1..3","+1.2.3","1.2.-3"}) {
        bool refused=false;
        try { (void)satisfies_version(invalid,invalid); }
        catch(const internal::Failure& e) {refused=e.code=="version";}
        assert(refused);
    }
    Work work;
    assert(work.matches("1.2.3","^1.2.0"));
    assert(work.constraintChecks==1);
    Work::spend(work.constraintOccurrences,edge_limit,edge_limit,"constraint occurrence");
    bool refused=false;
    try { Work::spend(work.constraintOccurrences,1,edge_limit,"constraint occurrence"); }
    catch(const internal::Failure& e) {
        refused=e.code=="resolution-budget"&&string(e.what()).find("65536")!=string::npos;
    }
    assert(refused && work.constraintOccurrences==edge_limit);
    work.depth(depth_limit);
    refused=false;
    try {work.depth(depth_limit+1);}
    catch(const internal::Failure& e) {refused=e.code=="resolution-budget";}
    assert(refused && work.maxDepth==depth_limit);
    assert(work.report().at("constraintChecks")==1);
    std::cout<<"CX_S23_DEPENDENCY_RESOLUTION_WORK_UNIT_PASS 20\n";
}
