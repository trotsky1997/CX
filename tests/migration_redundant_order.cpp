// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 15, 2};
    auto make_target = [&](const char* name, const char* kind) {
        Target t;
        t.name = name; t.kind = kind; t.output = name; t.origin = origin;
        t.units.push_back({string(name) + ".cpp", origin, {}, false});
        return t;
    };
    Graph graph;
    graph.profile = "Debug";
    graph.targets.emplace("math", make_target("math", "static"));
    graph.targets.emplace("stamp", make_target("stamp", "app"));
    graph.targets.emplace("prepare", make_target("prepare", "app"));
    auto app = make_target("viewer", "app");
    app.dependencies = {"math"};
    app.order = {"math"};
    app.build_only = {"stamp", "math", "prepare"};
    graph.targets.emplace("viewer", app);
    graph.roots = {"viewer"};

    const auto data = graph.data();
    const auto& entries = data.at("targets");
    const auto found = std::find_if(entries.begin(), entries.end(), [](const Json& row) {
        return row.at("name") == "viewer";
    });
    assert(found != entries.end());
    assert(found->at("dependencies") == Json::array({"math"}));
    assert(found->at("linkOrder") == Json::array({"math"}));
    assert(found->at("orderOnly") == Json::array({"stamp", "prepare"}));
    assert(app.build_only == Strings({"stamp", "math", "prepare"}));
    assert(graph.targets.at("viewer").build_only == app.build_only);
    auto link_only = app;
    link_only.build_only = {"math"};
    assert(link_only.data().at("orderOnly").empty());
    auto independent = app;
    independent.build_only = {"prepare", "stamp"};
    assert(independent.data().at("orderOnly") == Json::array({"prepare", "stamp"}));
    auto imported = app;
    imported.imports["external"] = Json{{"dependency","fixture:package@1.0.0"}};
    imported.order.push_back("external");
    imported.build_only.push_back("external");
    assert(imported.data().at("orderOnly") == Json::array({"stamp", "prepare", "external"}));

    auto invalid = graph;
    invalid.targets.at("viewer").imports["math"] = Json{{"dependency","fixture:package@1.0.0"}};
    bool rejected = false;
    try { (void)invalid.data(); }
    catch (const cx::internal::Failure& e) {
        assert(e.code == "migration-dependency");
        assert(e.evidence.at("diagnostics").at(0).at("message") ==
               "import name collides with workspace dependency");
        rejected = true;
    }
    assert(rejected);

    auto rejects = [&](const Graph& specimen, const char* message) {
        bool failed = false;
        try { (void)specimen.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-dependency");
            const auto& diagnostic = e.evidence.at("diagnostics").at(0);
            assert(diagnostic.at("message") == message && diagnostic.at("file") == "CMakeLists.txt");
            assert(diagnostic.at("line") == 15 && diagnostic.at("column") == 2);
            failed = true;
        }
        assert(failed);
    };
    auto missing = graph;
    missing.targets.at("viewer").build_only.push_back("unavailable-tool");
    rejects(missing, "unknown order-only target dependency unavailable-tool");
    auto import_only = graph;
    import_only.targets.at("viewer") = imported;
    rejects(import_only, "unknown order-only target dependency external");
    auto missing_link = graph;
    missing_link.targets.erase("math");
    rejects(missing_link, "unknown target dependency math");

    auto root_order = graph;
    root_order.roots = {"stamp", "viewer", "math"};
    assert(root_order.data().at("roots") == Json::array({"stamp", "viewer", "math"}));
    root_order.roots.clear();
    assert(root_order.data().at("roots").empty());

    auto identity_error = [&](const Graph& specimen, const char* file, int line, const char* message) {
        bool failed = false;
        try { (void)specimen.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-target");
            const auto& diagnostic = e.evidence.at("diagnostics").at(0);
            assert(diagnostic.at("message") == message && diagnostic.at("file") == file);
            assert(diagnostic.at("line") == line);
            failed = true;
        }
        assert(failed);
    };
    auto absent_root = graph;
    absent_root.roots.push_back("missing");
    identity_error(absent_root, "migration-graph", 1, "unknown selected root missing");
    auto duplicate_root = graph;
    duplicate_root.roots.push_back("viewer");
    identity_error(duplicate_root, "CMakeLists.txt", 15, "duplicate selected root viewer");
    auto bad_identity = graph;
    bad_identity.targets.at("viewer").name = "other";
    identity_error(bad_identity, "CMakeLists.txt", 15, "target name does not match graph identity viewer");
    auto empty_identity = graph;
    empty_identity.targets.emplace("", make_target("", "app"));
    identity_error(empty_identity, "CMakeLists.txt", 15, "target name does not match graph identity ");
}
