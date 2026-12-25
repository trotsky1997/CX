// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
#include <fstream>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-order-material-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    assert(fs::create_directory(root/"empty-order"));
    assert(fs::create_directory(root/"release-order"));
    std::ofstream(root/"ordinary.stamp")<<"source material";
    GeneratorAction base; base.id="base"; base.program="generator"; base.origin={"build.ninja",9,1};
    base.outputs={"output/generated.cpp"}; base.inputs={"source.txt","virtual/config.hpp","output/producer.txt"};
    base.order_only={"empty-order","ordinary.stamp","output","virtual","output/producer.txt","virtual/config.hpp",
                     "source.txt"};
    GeneratorAction debug=base; debug.id="debug"; debug.outputs={"output/debug.cpp"};
    debug.inputs={"debug.txt"}; debug.order_only={};
    GeneratorAction release=base; release.id="release"; release.outputs={"output/release.cpp"};
    release.inputs={"release.txt"}; release.order_only={"release-order"};
    auto spec=[](const GeneratorAction& action){return Json{{"actions",Json::array({action.data()})}};};
    const Json native={{"generators",spec(base)},{"generatorsDev",spec(debug)},{"generatorsRelease",spec(release)}};
    const std::set<string> outputs={"output/generated.cpp","output/producer.txt","output/debug.cpp","output/release.cpp"};
    const Json configured={{"virtual/config.hpp","no digest required"}};
    std::set<string> inputs={"already.txt"}, dirs={"include"};
    collect_candidate_action_material(root,native,outputs,configured,inputs,dirs);
    assert(inputs==std::set<string>({"already.txt","source.txt","ordinary.stamp","debug.txt","release.txt"}));
    assert(dirs==std::set<string>({"include","empty-order","release-order","output","virtual"}));
    // No represented generator specification does not change existing material.
    collect_candidate_action_material(root,Json::object(),outputs,configured,inputs,dirs);
    assert(inputs.size()==5 && dirs.size()==5);
}
