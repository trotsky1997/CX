// SPDX-License-Identifier: Apache-2.0
#include "native_named_graph.hpp"
#include <iostream>
#include "native_artifacts.hpp"
#include <cassert>
using namespace cx;

int main() {
    // The ledger unit controls selected root precedence and exact state/path
    // pairing. These are model inputs only, not a deliverable artifact report.
    NamedNativeArtifactLedger ledger;
    ledger.observe("app","lib",Path("app-dir/lib.a"),"linked");
    assert(ledger.products.at("lib")==Path("app-dir/lib.a"));
    assert(ledger.link_status.at("lib")=="linked");
    ledger.observe("lib","lib",Path("lib-dir/lib.a"),"cached");
    ledger.observe("another","lib",Path("another-dir/lib.a"),"linked");
    assert(ledger.products.at("lib")==Path("lib-dir/lib.a"));
    assert(ledger.link_status.at("lib")=="cached");
    ledger.observe("lib","lib",Path("new-lib-dir/lib.a"),"linked");
    ledger.observe("app","app",Path("app-dir/app"),"cached");
    assert(ledger.products.size()==2 && ledger.link_status.size()==2);
    assert(ledger.products.at("lib")==Path("new-lib-dir/lib.a"));
    assert(ledger.link_status.at("lib")=="linked");
    assert(ledger.products.at("app")==Path("app-dir/app") && ledger.link_status.at("app")=="cached");
    std::cout << "TRACE ledger: explicit root identity retained; paired lib=linked app=cached; observations="
              << ledger.products.size() << '\n';
    Plan plan{};
    Node root{};
    root.id = "app";
    root.deps = {"lib"};
    root.cfg["native"] = {{"kind","app"}};
    Node lib{};
    lib.id = "lib";
    lib.cfg["native"] = {{"kind","static"}};
    plan.nodes.emplace(lib.id, lib);
    auto expect = [&](string message) {
        bool rejected = false;
        try { (void)named_native_link_order(plan, root); }
        catch (const internal::Failure& e) {
            rejected = e.code == "module" && string(e.what()).contains(message);
        }
        assert(rejected);
    };
    assert(named_native_link_order(plan, root) == Strings{"lib"});
    for (const Json& bad : {Json("lib"), Json::object(), Json(nullptr)}) {
        root.cfg["native"]["linkOrder"] = bad;
        expect("array: app");
    }
    root.cfg["native"]["linkOrder"] = Json::array({"lib", 7});
    expect("nonempty dependency IDs: app");
    root.cfg["native"]["linkOrder"] = Json::array({""});
    expect("nonempty dependency IDs: app");
    root.cfg["native"]["linkOrder"] = Json::array({"lib","lib"});
    assert((named_native_link_order(plan, root) == Strings{"lib","lib"}));
    root.cfg["native"].erase("linkOrder");
    auto& dependency = plan.nodes.at("lib");
    dependency.cfg["native"] = Json::object();
    expect("selected static dependencies: lib");
    dependency.cfg["native"] = Json(nullptr);
    expect("selected static dependencies: lib");
    dependency.cfg["native"] = {{"kind","static"}, {"linkOrder", Json::array({false})}};
    expect("nonempty dependency IDs: lib");
    dependency.cfg["native"].erase("linkOrder");
    dependency.deps = {"base"};
    Node provider{};
    provider.id = "base";
    provider.cfg["native"] = {{"kind","shared"}};
    plan.nodes.emplace(provider.id, provider);
    expect("selected static dependencies: base");
    plan.nodes.at("base").cfg["native"]["kind"] = "static";
    assert((named_native_link_order(plan, root) == Strings{"lib","base"}));
    root.cfg.erase("native");
    expect("native metadata: app");
}
