// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;

int main() {
    Package first;
    first.name = "Lib";
    first.version = "1.0";
    first.compat_version = "1.0";
    first.descriptor = "first/Lib.cps";
    first.components = {{"common", {{"type", "interface"}}}};
    Package second = first;
    second.version = "1.1";
    second.descriptor = "second/Lib.cps";
    second.components["api"] = {{"type", "interface"}, {"configurations", {
        {"Debug", Json::object()}
    }}};
    Package third = second;
    third.version = "1.2";
    third.descriptor = "third/Lib.cps";
    third.components["api"]["configurations"]["Release"] = Json::object();

    const auto selected = resolve({first, second, third}, {"Lib:api@Debug"});
    assert(selected && selected->selected.size() == 1);
    assert(selected->selected[0]["descriptor"] == "second/Lib.cps");
    const auto release = resolve({first, second, third}, {"Lib:api@Release"});
    assert(release && release->selected[0]["descriptor"] == "third/Lib.cps");
    assert(release->selected[0]["configuration"] == "Release");
    const auto preferred = resolve({third, second, first}, {"Lib:api@Debug"});
    assert(preferred && preferred->selected[0]["descriptor"] == "third/Lib.cps");

    const auto absent = resolve({first}, {"Lib:api"});
    assert(!absent && absent.error().code == "component-not-found");
    const auto no_release = resolve({second}, {"Lib:api@Release"});
    assert(!no_release && no_release.error().code == "configuration-not-found");

    auto malformed = second;
    malformed.components["api"]["configurations"]["Debug"] = Json::array();
    const auto invalid = resolve({malformed, third}, {"Lib:api@Debug"});
    assert(!invalid && invalid.error().code == "invalid-configuration");
    // A prior root's selected package cannot be silently switched to another
    // installed descriptor to satisfy a subsequent component request.
    const auto conflict = resolve({first, second}, {"Lib:common", "Lib:api"});
    assert(!conflict && conflict.error().code == "component-not-found");

    Package consumer;
    consumer.name = "App";
    consumer.version = "1";
    consumer.descriptor = "app/App.cps";
    consumer.requirements["Lib"] = {{"version", "1.0"}};
    consumer.components = {{"main", {{"type", "interface"}, {"requires", Json::array({"Lib:api@Release"})}}}};
    const auto dependency = resolve({consumer, first, second, third}, {"App:main"});
    assert(dependency && dependency->selected.size() == 2);
    assert(dependency->selected[1]["descriptor"] == "third/Lib.cps");

    auto lib15 = third;
    lib15.version = "1.5";
    lib15.descriptor = "one-five/Lib.cps";
    auto lib25 = lib15;
    lib25.version = "2.5";
    lib25.descriptor = "two-five/Lib.cps";
    lib25.components["extra"] = {{"type", "interface"}};
    auto first_requester = consumer;
    first_requester.name = "First";
    first_requester.requirements["Lib"] = {{"version", ">=1.0 && <2.0"}};
    auto next_requester = first_requester;
    next_requester.name = "Next";
    next_requester.requirements["Lib"] = {{"version", ">=1.4 && <2.0"}};
    const auto intersection = resolve({first_requester, next_requester, lib15, lib25},
                                      {"First:main", "Next:main"});
    assert(intersection && intersection->selected.size() == 3);
    unsigned selected_lib=0;
    for (const auto& item : intersection->selected) if (item["package"] == "Lib") {
        ++selected_lib;
        assert(item["version"] == "1.5");
    }
    assert(selected_lib == 1);

    next_requester.requirements["Lib"]["version"] = ">=2.0 && <3.0";
    const auto disjoint = resolve({first_requester, next_requester, lib15, lib25},
                                  {"First:main", "Next:main"});
    assert(!disjoint && disjoint.error().code == "cps-conflict");
    assert(disjoint.error().source == lib15.descriptor);
    assert(disjoint.error().message ==
           "selected package Lib@1.5 does not satisfy another requirement from Next: version requirement '>=2.0 && <3.0' is not satisfied");

    next_requester.requirements["Lib"] = {{"version", ">=1.0 && <3.0"}, {"components", Json::array({"extra"})}};
    const auto component_conflict = resolve({first_requester, next_requester, lib15, lib25},
                                             {"First:main", "Next:main"});
    assert(!component_conflict && component_conflict.error().code == "cps-conflict");
    assert(component_conflict.error().source == lib15.descriptor);
    assert(component_conflict.error().message ==
           "selected package Lib@1.5 does not satisfy another requirement from Next: required component 'extra' is missing");

    next_requester.requirements["Lib"] = {{"version", ">=bad"}};
    const auto invalid_constraint = resolve({first_requester, next_requester, lib15, lib25},
                                            {"First:main", "Next:main"});
    assert(!invalid_constraint && invalid_constraint.error().code != "cps-conflict");

    auto no_defaults = first;
    auto default_debug = second;
    default_debug.default_components = {"api"};
    auto default_release = third;
    default_release.default_components = {"common", "api"};
    default_release.configurations = {"Debug", "Release"};
    const auto default_choice = resolve({no_defaults, default_debug, default_release}, {"Lib"});
    assert(default_choice && default_choice->selected.size() == 1);
    assert(default_choice->selected[0]["descriptor"] == "second/Lib.cps");
    assert(default_choice->selected[0]["configuration"] == "Debug");
    const auto configured_default = resolve({no_defaults, default_debug, default_release}, {"Lib@Release"});
    assert(configured_default && configured_default->selected.size() == 2);
    for (const auto& item : configured_default->selected) {
        assert(item["descriptor"] == "third/Lib.cps");
        assert(item["configuration"] == "Release");
    }
    const auto absent_defaults = resolve({no_defaults}, {"Lib"});
    assert(!absent_defaults && absent_defaults.error().code == "cps-component");
    assert(absent_defaults.error().source == no_defaults.descriptor);
    auto broken_defaults = default_debug;
    broken_defaults.default_components = {"api", "invalid"};
    const auto malformed_default = resolve({broken_defaults, default_release}, {"Lib@Release"});
    assert(!malformed_default && malformed_default.error().code == "component-not-found");
    assert(malformed_default.error().source == broken_defaults.descriptor);
    const auto locked_default = resolve({no_defaults, default_debug}, {"Lib:common", "Lib"});
    assert(!locked_default && locked_default.error().code == "cps-component");
}
