// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_multi_configuration_artifacts.hpp"

#include <cassert>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::cps;

Json observed_artifact(const string& node, const string& config, const string& path,
                       const string& kind) {
    return {{"node", node}, {"component", "Core"}, {"package", "Example"},
            {"version", "1.0"}, {"kind", kind}, {"path", path},
            {"configuration", config}, {"role", "target"},
            {"target", "windows-x64"}, {"targetTriple", "x86_64-pc-windows-msvc"},
            {"sourceKind", "workspace"}, {"sourceDirectory", "C:/src/core"},
            {"workspaceMember", "core"}, {"state", "produced"}, {"linkStatus", "linked"}};
}

Json observed_report(const string& configuration, const string& target,
                     const Json& artifacts, const Json& nodes) {
    return {{"format", "cx-build-artifacts/1"}, {"command", "build"},
            {"status", "produced"}, {"ok", true}, {"workspace", "C:/src"},
            {"target", target}, {"targetTriple", "x86_64-pc-windows-msvc"},
            {"configuration", configuration}, {"artifacts", artifacts},
            {"graph", {{"nodes", nodes}, {"roots", Json::array()},
                       {"edgeModel", "native-plan-deps"}}}};
}

Json graph_node(const string& id) {
    return {{"id", id}, {"kind", "shared"}, {"role", "target"},
            {"dependencies", Json::array()}, {"runtimeDependencies", Json::array()},
            {"tools", Json::array()}, {"package", "Example"}};
}

template<class F> void rejects(F action) {
    bool caught = false;
    try { action(); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}
} // namespace

int main() {
    const auto dev = observed_artifact("core", "dev", "C:/out/dev/core.dll", "shared");
    const auto release = observed_artifact("core", "release", "C:/out/release/core.dll", "shared");
    auto import = observed_artifact("core", "dev", "C:/out/dev/core.lib", "shared");
    import["product"] = "import-library";
    auto runtime = dev;
    runtime["product"] = "runtime";
    const auto other = observed_artifact("other", "dev", "C:/out/dev/other.lib", "static");
    auto dev_report = observed_report("dev", "windows-x64", Json::array({dev, import}),
                                      Json::array({graph_node("core")}));
    auto release_report = observed_report("release", "windows-x64", Json::array({release}),
                                          Json::array({graph_node("core")}));
    auto extra = observed_report("dev", "windows-x64", Json::array({other}),
                                 Json::array({graph_node("other")}));
    auto foreign = observed_report("dev", "linux-x64", Json::array(), Json::array());
    const std::vector<Json> reports{release_report, foreign, dev_report, extra};
    const auto debug = select_native_artifacts(reports, {"windows-x64", "dev"});
    assert(debug.at("artifacts").size() == 3);
    assert(debug.at("artifacts").at(0) == dev);
    assert(debug.at("artifacts").at(1) == import);
    assert(debug.at("artifacts").at(2) == other);
    assert(debug.at("graph").at("nodes").size() == 2);
    const auto optimized = select_native_artifacts(reports, {"windows-x64", "release"});
    assert(optimized.at("artifacts") == Json::array({release}));
    rejects([&] { select_native_artifacts(reports, {"windows-x64", "missing"}); });
    rejects([&] { select_native_artifacts(reports, {"missing", "dev"}); });
    rejects([&] { select_native_artifacts({dev_report, dev_report}, {"windows-x64", "dev"}); });
    auto bad = dev_report;
    bad["artifacts"][0]["configuration"] = "release";
    rejects([&] { select_native_artifacts({bad}, {"windows-x64", "dev"}); });
    bad = dev_report;
    bad["ok"] = false;
    rejects([&] { select_native_artifacts({bad}, {"windows-x64", "dev"}); });
    bad = extra;
    bad["graph"]["nodes"][0]["id"] = "core";
    bad["graph"]["nodes"][0]["kind"] = "static";
    rejects([&] { select_native_artifacts({dev_report, bad}, {"windows-x64", "dev"}); });

    NativePackageLayout layout;
    layout.package = "Example";
    layout.configurations = {{"dev", "Debug", {}}, {"release", "Release", {}}};
    rejects([&] { export_multi_configuration_artifacts(layout, "windows-x64", {dev_report}); });
    layout.configurations.push_back({"dev", "Debug", {}});
    rejects([&] { export_multi_configuration_artifacts(layout, "windows-x64", reports); });
}
