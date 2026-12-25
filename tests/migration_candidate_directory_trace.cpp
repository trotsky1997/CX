// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
#include <fstream>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-directory-trace-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup {Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    const auto src=root/"src", stage=root/"candidate";
    assert(fs::create_directory(src)); assert(fs::create_directory(stage));
    assert(fs::create_directory(src/"source-empty"));
    assert(fs::create_directory(src/"already"));
    assert(fs::create_directory(stage/"already"));
    std::ofstream(stage/"already/retained.txt")<<"unchanged";
    GeneratorAction action; action.id="generated"; action.program="generator";
    action.outputs={"future/result.cpp"}; action.order_only={"source-empty","future","already"};
    const Json native={{"generators",{{"actions",Json::array({action.data()})}}}};
    const std::set<string> outputs={"future/result.cpp"};
    std::set<string> inputs,dirs;
    // Use the real production collector and materializer; observe receipt
    // rows after the corresponding filesystem effects, not fabricated flags.
    collect_candidate_action_material(src,native,outputs,Json::object(),inputs,dirs);
    assert(inputs.empty() && dirs==std::set<string>({"already","future","source-empty"}));
    Json probes=Json::object();
    auto trace=materialize_candidate_directories(src,stage,dirs,outputs,probes);
    assert(trace==Json::array({
        Json{{"path","already"},{"outcome","present"}},
        Json{{"path","future"},{"outcome","created-generated"}},
        Json{{"path","source-empty"},{"outcome","created-source"}}
    }));
    for(const auto& event:trace) assert(fs::is_directory(stage/path(event.at("path").get<string>())));
    assert(fs::is_regular_file(stage/"already/retained.txt"));
    assert(!fs::exists(stage/"future/result.cpp"));
    assert(probes==Json({{"source-empty",{{"directory",true}}}}));
    auto again=materialize_candidate_directories(src,stage,dirs,outputs,probes);
    for(const auto& row:again) assert(row.at("outcome")=="present");
    assert(again.size()==3 && probes.size()==1);
}
