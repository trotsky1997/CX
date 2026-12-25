// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make = [](const char* name, int line) {
        Target t;
        t.name = name; t.kind = "static"; t.output = name;
        t.origin = {"CMakeLists.txt",line,3};
        t.units = {{string(name)+".cpp",t.origin,{},false}};
        return t;
    };
    Graph graph;
    graph.targets.emplace("a",make("a",11));
    graph.targets.emplace("b",make("b",22));
    graph.targets.emplace("c",make("c",33));
    graph.targets.emplace("d",make("d",44));
    graph.roots = {"a"};
    graph.targets.at("a").dependencies = {"b","c"};
    graph.targets.at("a").order = {"b","c","b"};
    graph.targets.at("b").build_only = {"d"};
    graph.targets.at("c").dependencies = {"d"};
    graph.targets.at("c").order = {"d"};
    auto result = graph.data();
    assert(result.at("targets")[0].at("linkOrder") == Json::array({"b","c","b"}));
    assert(result.at("targets")[1].at("orderOnly") == Json::array({"d"}));

    auto redundant = graph;
    redundant.targets.at("a").build_only = {"b","d"};
    assert(redundant.data().at("targets")[0].at("orderOnly") == Json::array({"d"}));
    auto nonlocal = graph;
    nonlocal.targets.at("d").imports["external"] = Json{{"dependency","fixture:package@1.0.0"}};
    nonlocal.targets.at("d").order = {"external","external"};
    assert(nonlocal.data().at("targets")[3].at("linkOrder") == Json::array({"external","external"}));

    auto rejects = [&](const Graph& specimen, int line, const char* msg) {
        bool rejected = false;
        try { (void)specimen.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-cycle");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == line &&
                   d.at("column") == 3 && d.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    auto mixed = graph;
    mixed.targets.at("d").build_only = {"a"};
    rejects(mixed,44,"target dependency cycle at d -> a");
    auto linked = graph;
    linked.targets.at("b").dependencies = {"a"};
    linked.targets.at("b").order = {"a"};
    rejects(linked,22,"target dependency cycle at b -> a");
    auto self = graph;
    self.targets.at("a").build_only = {"a"};
    rejects(self,11,"target dependency cycle at a -> a");
    auto self_link = graph;
    self_link.targets.at("a").dependencies = {"a"};
    self_link.targets.at("a").order = {"a"};
    rejects(self_link,11,"target dependency cycle at a -> a");
    auto disconnected = graph;
    disconnected.targets.emplace("x",make("x",55));
    disconnected.targets.emplace("y",make("y",66));
    disconnected.targets.at("x").build_only = {"y"};
    disconnected.targets.at("y").build_only = {"x"};
    rejects(disconnected,66,"target dependency cycle at y -> x");
    assert(graph.data() == result);
}
