// SPDX-License-Identifier: Apache-2.0
#include "../src/native_named_graph.hpp"
#include <cassert>

int main() {
    using namespace cx;
    Plan plan{};
    auto node = [&](string name, Strings deps, string kind="static") -> Node& {
        Node n{};
        n.id=name; n.alias=name; n.deps=std::move(deps);
        n.cfg={{"native",{{"kind",kind}}}};
        return plan.nodes.emplace(name,std::move(n)).first->second;
    };
    auto& app=node("app",{"left","right"},"app");
    node("left",{"base"});
    node("right",{"base","extra"});
    node("base",{});
    node("extra",{});
    app.cfg["native"]["linkOrder"]={"right","left"};
    assert((named_native_link_order(plan,app)==Strings{"right","left","base","extra"}));
    app.cfg["native"]["linkOrder"]={"right","left","right"};
    assert((named_native_link_order(plan,app)==Strings{"right","left","base","extra","right","base","extra"}));
    // A host-only library cannot be linked into the target root, directly
    // or transitively. A coherent host closure remains independently valid.
    auto role_failure = [&](const string& expected) {
        try { (void)named_native_link_order(plan, app); }
        catch (const internal::Failure& error) {
            return error.code == "module" && string(error.what()).contains("role mismatch: " + expected);
        }
        return false;
    };
    plan.nodes.at("right").is_host = true;
    assert(role_failure("right"));
    plan.nodes.at("right").is_host = false;
    plan.nodes.at("base").is_host = true;
    assert(role_failure("base"));
    for (auto& [id, item] : plan.nodes) item.is_host = true;
    assert((named_native_link_order(plan, app) == Strings{"right","left","base","extra","right","base","extra"}));
    for (auto& [id, item] : plan.nodes) item.is_host = false;
    app.cfg["native"]["linkOrder"]={"right"};
    bool rejected=false;
    try { (void)named_native_link_order(plan,app); } catch(const internal::Failure&) {rejected=true;}
    assert(rejected);
    app.cfg["native"].erase("linkOrder");
    plan.nodes.at("base").deps={"left"};
    rejected=false;
    try { (void)named_native_link_order(plan,app); } catch(const internal::Failure&) {rejected=true;}
    assert(rejected);
    Json native=Json::object();
    native["target"]["linux-x64"]["common"]["flags"]={"-DSELECTED"};
    native["target"]["linux-x64"]["link"]={"-pthread"};
    native["target"]["windows-x64"]["common"]["flags"]={"-DOTHER"};
    auto linux=named_native_target(native,"linux-x64");
    assert(linux.at("common").at("flags").at(0)=="-DSELECTED");
    assert(linux.at("link").at(0)=="-pthread");
    assert(named_native_target(native,"macos-arm64").empty());
    auto& local_provider = plan.nodes.at("left");
    local_provider.cfg["native"]["modules"] = true;
    local_provider.cfg["native"]["moduleInterfaces"]["support/async.cppm"] = "PUBLIC";
    local_provider.cfg["exports"] = {"cx.async", "std", "cx.runtime"};
    assert(named_local_extension_provider(local_provider, "cx.async", "support/async.cppm", true));
    assert(!named_local_extension_provider(local_provider, "cx.async", "support/async.cppm", false));
    assert(!named_local_extension_provider(local_provider, "cx.async", "other.cppm", true));
    assert(!named_local_extension_provider(local_provider, "std", "support/async.cppm", true));
    assert(!named_local_extension_provider(local_provider, "cx.runtime", "support/async.cppm", true));
    local_provider.cfg["native"]["moduleInterfaces"]["support/async.cppm"] = "PRIVATE";
    assert(!named_local_extension_provider(local_provider, "cx.async", "support/async.cppm", true));
    auto invalid=native;
    invalid["target"]["linux-x64"]["manifest"]="unexpected";
    rejected=false;
    try { (void)named_native_target(invalid,"linux-x64"); } catch(const internal::Failure&) {rejected=true;}
    assert(rejected);
}
