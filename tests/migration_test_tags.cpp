// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 9, 2};
    Target target;
    target.name = "probe";
    target.kind = "app";
    target.output = "probe";
    target.origin = origin;
    target.units.push_back({"probe.cpp", origin, {}, false});
    const Test alpha{"alpha", {"--alpha"}, 12, {"fast", "parser"}, origin};
    const Test beta{"beta", {}, 0, {"slow", "network-free"}, origin};
    const Test ordinary{"ordinary", {}, 0, {}, origin};

    target.tests = {alpha};
    const auto single = target.config().at("native");
    assert(single.at("kind") == "test" && single.at("label") == "alpha");
    assert(single.at("tags") == Json::array({"fast", "parser"}));
    assert(single.at("arguments") == Json::array({"--alpha"}) && single.at("timeout") == 12);
    assert(!single.contains("tests"));
    const auto report = target.data();
    assert(report.at("tests").at(0).at("labels") == single.at("tags"));

    target.tests = {alpha, beta, ordinary};
    const auto multiple = target.config().at("native");
    assert(multiple.at("kind") == "test" && !multiple.contains("tags") && !multiple.contains("label"));
    const auto& cases = multiple.at("tests");
    assert(cases.size() == 3);
    assert(cases[0].at("label") == "alpha" && cases[0].at("tags") == single.at("tags"));
    assert(cases[0].at("timeout") == 12 && cases[0].at("arguments") == single.at("arguments"));
    assert(cases[1].at("label") == "beta" && cases[1].at("tags") == Json::array({"slow", "network-free"}));
    assert((cases[2] == Json{{"label", "ordinary"}}));
    const auto evidence = target.data().at("tests");
    assert(evidence[0].at("labels") == cases[0].at("tags"));
    assert(evidence[1].at("labels") == cases[1].at("tags"));
    assert(evidence[2].at("labels").empty());

    target.tests = {ordinary};
    assert(!target.config().at("native").contains("tags"));
    target.tests.clear();
    const auto app = target.config().at("native");
    assert(app.at("kind") == "app" && !app.contains("tags") && !app.contains("tests"));

    target.kind = "static";
    target.tests = {alpha};
    bool rejected = false;
    try { (void)target.config(); }
    catch (const cx::internal::Failure& e) {
        assert(e.code == "migration-test");
        assert(e.evidence.at("diagnostics").at(0).at("line") == 9);
        rejected = true;
    }
    assert(rejected);
}
