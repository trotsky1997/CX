// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;
    Package p;
    p.name = "app";
    p.version = "1.0";
    p.descriptor = "fixture/app.cps";
    p.prefix = "fixture";
    p.configurations = {"Debug", "Release"};
    p.components = {
        {"entry", {{"type", "interface"}, {"requires", Json::array({":core@Debug"})}}},
        {"core", {{"type", "interface"}, {"configurations", {
            {"Debug", {{"requires", Json::array({":core@Release"})}}},
            {"Release", Json::object()}
        }}}}
    };
    auto acyclic = resolve({p}, {"app:entry@Debug"});
    assert(acyclic && acyclic->selected.size() == 3);
    assert(acyclic->selected[1]["name"] == "app:core");
    assert(acyclic->selected[1]["configuration"] == "Debug");
    assert(acyclic->selected[2]["configuration"] == "Release");
    p.components["core"]["configurations"]["Release"]["requires"] = Json::array({":core@Debug"});
    auto cyclic = resolve({p}, {"app:entry@Debug"});
    assert(!cyclic && cyclic.error().code == "cps-cycle");
    assert(cyclic.error().source == p.descriptor);
    assert(cyclic.error().message == "component dependency cycle: app:core@Debug -> app:core@Release -> app:core@Debug");

    Package q;
    q.name = "other";
    q.version = "1.0";
    q.descriptor = "fixture/other.cps";
    q.prefix = "fixture";
    q.components = {{"core", {{"type", "interface"}, {"requires", Json::array({"app:entry"})}}}};
    p.components["core"]["configurations"]["Release"].erase("requires");
    p.components["entry"]["requires"] = Json::array({"other:core"});
    p.requirements["other"] = Json::object();
    q.requirements["app"] = Json::object();
    auto across = resolve({p, q}, {"app:entry@Debug"});
    assert(!across && across.error().code == "cps-cycle");
    assert(across.error().message == "component dependency cycle: app:entry@Debug -> other:core -> app:entry@Debug");
    p.components["entry"]["requires"] = Json::array({":entry@Release"});
    // Same component in a distinct configuration is not a cycle; remove its
    // own back-edge in the Release configuration.
    p.components["entry"]["configurations"] = {
        {"Debug", Json::object()}, {"Release", {{"requires", Json::array()}}}
    };
    auto separate = resolve({p}, {"app:entry@Debug"});
    assert(separate && separate->selected.size() == 2);
}
