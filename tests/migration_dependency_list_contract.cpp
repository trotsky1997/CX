// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    Location origin{"CMakeLists.txt", 19, 3};
    auto make = [&](const char* name, const char* kind) {
        Target t;
        t.name = name; t.kind = kind; t.output = name; t.origin = origin;
        t.units = {{string(name)+".cpp", origin, {}, false}};
        return t;
    };
    Graph graph;
    graph.targets.emplace("a",make("a","static"));
    graph.targets.emplace("b",make("b","static"));
    graph.targets.emplace("tool",make("tool","app"));
    auto app = make("viewer","app");
    app.dependencies = {"a","b"};
    app.order = {"a","b","a"};
    app.build_only = {"tool","a"};
    graph.targets.emplace("viewer",app);
    graph.roots = {"viewer"};
    auto row = [](const Graph& g) {
        auto data = g.data();
        return data.at("targets").back();
    };
    auto repeated = row(graph);
    assert(repeated.at("linkOrder") == Json::array({"a","b","a"}));
    assert(repeated.at("dependencies") == Json::array({"a","b"}));
    assert(repeated.at("orderOnly") == Json::array({"tool"}));
    auto imported = graph;
    auto& consumer = imported.targets.at("viewer");
    consumer.imports["remote-package"] = Json{{"dependency","fixture:package@1.0.0"}};
    consumer.order = {"a","remote-package","b","remote-package","a"};
    assert(row(imported).at("linkOrder") == Json(consumer.order));
    auto ordinary = graph;
    ordinary.targets.at("viewer").order = {"b","a"};
    assert(row(ordinary).at("linkOrder") == Json::array({"b","a"}));
    assert(graph.targets.at("viewer").build_only == app.build_only);

    auto rejects = [&](const Graph& specimen, const char* msg) {
        bool rejected = false;
        try { (void)specimen.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-dependency");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == 19 &&
                   d.at("column") == 3 && d.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    auto bad = graph;
    bad.targets.at("viewer").dependencies.push_back("a");
    rejects(bad,"duplicate target dependency a");
    bad = graph;
    bad.targets.at("viewer").build_only.push_back("tool");
    rejects(bad,"duplicate order-only target dependency tool");
    bad = graph;
    bad.targets.at("viewer").build_only.push_back("a");
    rejects(bad,"duplicate order-only target dependency a");
    bad = graph;
    bad.targets.at("viewer").order = {"a","a"};
    rejects(bad,"incomplete link order for viewer");
}
