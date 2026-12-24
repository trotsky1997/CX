// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_incremental.hpp"

#include <cassert>
#include <optional>
#include <string>
#include <vector>

using cx::msvc::ActionObservation;
using cx::msvc::FileObservation;
using cx::msvc::compare;

int main() {
    const FileObservation source{"main.cpp", true, 10, 100};
    const FileObservation dep{"header.hpp", true, 20, 200};
    const FileObservation out{"main.obj", true, 30, 300};
    ActionObservation base{"v143", "10.0", "x64", "Debug", "MDd",
                           {"cl", "/c", "main.cpp"}, {}, {source, dep}, {out}, {"main.cpp"}, true};
    auto expect = [&](ActionObservation changed, std::vector<std::string> reasons) {
        const auto decision = compare(base, changed);
        assert(decision.rebuild);
        assert(decision.reasons == reasons);
    };

    auto fresh = compare(std::nullopt, base);
    assert(fresh.rebuild && fresh.reasons == std::vector<std::string>{"no_previous"});

    auto unsuccessful = base; unsuccessful.successful = false;
    assert(compare(unsuccessful, base).reasons == std::vector<std::string>{"prior_unsuccessful"});
    auto changed = base; changed.toolset = "v144";
    expect(changed, {"compiler_identity_changed"});
    changed = base; changed.sdk = "11.0";
    expect(changed, {"compiler_identity_changed"});
    changed = base; changed.configuration = "Release";
    expect(changed, {"configuration_changed"});
    changed = base; changed.target = "arm64";
    expect(changed, {"configuration_changed"});
    changed = base; changed.runtime = "MTd";
    expect(changed, {"configuration_changed"});
    changed = base; changed.argv.push_back("/O2");
    expect(changed, {"options_changed"});
    changed = base; changed.inputs.push_back({"extra.cpp", true, 1, 1}); changed.sources.push_back("extra.cpp");
    expect(changed, {"source_added"});
    changed = base; changed.inputs.erase(changed.inputs.begin()); changed.sources.clear();
    expect(changed, {"source_removed"});
    changed = base; changed.inputs.push_back({"extra.hpp", true, 1, 1});
    expect(changed, {"dependency_added"});
    changed = base; changed.inputs.pop_back();
    expect(changed, {"dependency_removed"});
    changed = base; changed.inputs[0].mtime_ticks++;
    expect(changed, {"input_mtime_changed"});
    changed = base; changed.inputs[1].size++;
    expect(changed, {"input_size_changed"});
    changed = base; changed.outputs[0].exists = false;
    expect(changed, {"output_missing"});

    changed = base;
    changed.successful = false;
    changed.toolset = "v144";
    changed.configuration = "Release";
    changed.argv.push_back("/O2");
    changed.inputs.push_back({"extra.cpp", true, 1, 1});
    changed.sources.push_back("extra.cpp");
    changed.inputs[0].mtime_ticks++;
    changed.inputs[1].size++;
    changed.outputs[0].exists = false;
    const auto ordered = compare(unsuccessful, changed);
    assert(ordered.reasons == std::vector<std::string>({
        "prior_unsuccessful", "compiler_identity_changed", "configuration_changed",
        "options_changed", "source_added", "input_mtime_changed", "input_size_changed",
        "output_missing"}));
    assert(!compare(base, base).rebuild);
    return 0;
}
