// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-directory-material-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup {Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    const auto src=root/"src", stage=root/"candidate";
    assert(fs::create_directory(src)); assert(fs::create_directory(stage));
    assert(fs::create_directory(src/"empty"));
    Json probes=Json::object();
    auto records=materialize_candidate_directories(src,stage,{"empty","virtual"},{"virtual/out.cpp"},probes);
    assert(fs::is_directory(stage/"empty") && fs::is_directory(stage/"virtual"));
    assert(!fs::exists(stage/"virtual/out.cpp"));
    assert(probes.at("empty").at("directory")==true && !probes.contains("virtual"));
    assert(records.size()==2);
    assert(materialize_candidate_directories(src,stage,{}, {},probes).empty());
    bool rejected=false;
    try {(void)materialize_candidate_directories(src,stage,{"unavailable"},{},probes);}
    catch(const internal::Failure& e) {
        assert(e.code=="migration");
        assert(string(e.what())=="missing include directory unavailable");
        rejected=true;
    }
    assert(rejected && !fs::exists(stage/"unavailable"));
}
