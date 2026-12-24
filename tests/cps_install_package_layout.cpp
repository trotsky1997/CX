// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_install_package_layout.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::cps;

namespace {

Json artifact(const string& package, const string& component, const string& node,
              const string& kind, const string& configuration) {
    const auto path = std::filesystem::absolute(
        Path("staged") / configuration / (node + ".product")).lexically_normal();
    return {{"node", node}, {"component", component}, {"package", package},
            {"version", "1.2.0"}, {"kind", kind}, {"configuration", configuration},
            {"path", path.generic_string()}, {"role", "target"},
            {"target", "test-target"}, {"targetTriple", "test-triple"},
            {"sourceKind", "workspace"}, {"workspaceMember", package}};
}

Json report() {
    Json artifacts = Json::array();
    for (const string config : {"dev", "release"}) {
        artifacts.push_back(artifact("Alpha", "core", "alpha", "static", config));
        artifacts.push_back(artifact("Beta", "shared", "beta", "shared", config));
        artifacts.push_back(artifact("Tools", "cli", "tools", "tool", config));
    }
    return {{"format", "cx-build-artifacts/1"}, {"status", "produced"},
            {"ok", true}, {"artifacts", artifacts}};
}

NativePackageLayout layout(const string& package, const string& component,
                           const string& node, const string& extension) {
    NativePackageLayout p;
    p.package = package;
    p.version = "1.2.0";
    p.prefix = Path("install");
    p.descriptor = Path("lib") / "cps" / package / (package + ".cps");
    p.description = {{"cps_version", "0.13.0"}, {"name", package}, {"version", p.version},
                     {"components", {{component, {{"type", "interface"}}},
                                      {"headers", {{"type", "interface"},
                                                   {"includes", Json::array({"@prefix@/include"})}}}}}};
    p.configurations = {
        {"dev", "Debug", {{node, Path("products") / "Debug" / (node + extension)}}},
        {"release", "Release", {{node, Path("products") / "Release" / (node + extension)}}}
    };
    return p;
}

template<class F>
void expect_invalid(F f) {
    bool caught = false;
    try { f(); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

const PackageLayoutDocument& document_named(const PackageLayoutExport& p, const Path& name) {
    for (const auto& document : p.documents)
        if (document.destination.filename() == name) return document;
    throw std::runtime_error("Missing document");
}

void test_multi_package_layout() {
    auto alpha = layout("Alpha", "core", "alpha", ".a");
    auto beta = layout("Beta", "shared", "beta", ".so");
    auto tools = layout("Tools", "cli", "tools", "");
    auto exports = export_native_package_layouts({tools, beta, alpha}, report());
    assert(exports.size() == 3);
    assert(exports[0].package == "Alpha" && exports[1].package == "Beta" && exports[2].package == "Tools");
    const string types[] = {"archive", "dylib", "executable"};
    const string components[] = {"core", "shared", "cli"};
    const string nodes[] = {"alpha", "beta", "tools"};
    const string extensions[] = {".a", ".so", ""};
    for (std::size_t i = 0; i < exports.size(); ++i) {
        const auto& p = exports[i];
        assert(p.documents.size() == 3);
        const auto& master = document_named(p, p.package + ".cps");
        assert(master.document.at("components").at(components[i]).at("type") == types[i]);
        assert(!master.document.at("components").at(components[i]).contains("location"));
        assert(master.document.at("components").at("headers").at("includes")[0] == "@prefix@/include");
        for (const string config : {"Debug", "Release"}) {
            const auto& appendix = document_named(p, p.package + "@" + config + ".cps");
            assert(appendix.document.at("configuration") == config);
            assert(appendix.document.at("components").at(components[i]).at("location") ==
                   "@prefix@/products/" + config + "/" + nodes[i] + extensions[i]);
            assert(appendix.sources.size() == 1);
            assert(appendix.sources[0].at("configuration") == (config == "Debug" ? "dev" : "release"));
            assert(appendix.sources[0].at("node") == nodes[i]);
            assert(appendix.destination.parent_path() == master.destination.parent_path());
        }
    }
    // Reordering inputs and configuration declarations leaves output stable.
    std::reverse(alpha.configurations.begin(), alpha.configurations.end());
    auto again = export_native_package_layouts({alpha, beta, tools}, report());
    for (std::size_t i = 0; i < exports.size(); ++i)
        for (std::size_t j = 0; j < exports[i].documents.size(); ++j) {
            assert(exports[i].documents[j].destination == again[i].documents[j].destination);
            assert(exports[i].documents[j].document == again[i].documents[j].document);
        }
}

void test_reject_unsupported_inputs() {
    auto alpha = layout("Alpha", "core", "alpha", ".a");
    auto bad = alpha;
    bad.configurations[0].artifacts[0].destination = Path("../escape.a");
    expect_invalid([&] { export_native_package_layouts({bad}, report()); });
    bad = alpha;
    bad.configurations[0].artifacts[0].node = "missing";
    expect_invalid([&] { export_native_package_layouts({bad}, report()); });
    bad = alpha;
    bad.configurations[1].artifacts[0].destination = bad.configurations[0].artifacts[0].destination;
    expect_invalid([&] { export_native_package_layouts({bad}, report()); });
    auto r = report();
    r["artifacts"][0]["role"] = "host";
    expect_invalid([&] { export_native_package_layouts({alpha}, r); });
    r = report();
    r["artifacts"][0]["kind"] = "unknown";
    expect_invalid([&] { export_native_package_layouts({alpha}, r); });
    r = report();
    r["status"] = "failed";
    expect_invalid([&] { export_native_package_layouts({alpha}, r); });
    expect_invalid([&] { export_native_package_layouts({alpha, alpha}, report()); });
}

} // namespace

int main() {
    test_multi_package_layout();
    test_reject_unsupported_inputs();
}
