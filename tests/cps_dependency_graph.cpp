// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_dependency_graph.hpp"

#include <cassert>
#include <fstream>
#include <iostream>

namespace {
using namespace cx;
using namespace cx::cps;

Package package(string name, Json components, Strings defaults = {}) {
    Package p;
    p.name = std::move(name);
    p.descriptor = Path("/virtual") / (p.name + ".cps");
    p.prefix = Path("/virtual");
    p.default_components = std::move(defaults);
    p.configurations = {"debug", "release"};
    p.components = std::move(components);
    return p;
}

Json interface_component(Json fields = Json::object()) {
    fields["type"] = "interface";
    return fields;
}

void diamond_graph() {
    auto a = package("A", {{"root", interface_component({{"requires", Json::array({"B:left", "C:right"})}})}});
    auto b = package("B", {{"left", interface_component({{"requires", Json::array({"D:base"})}})}});
    auto c = package("C", {{"right", interface_component({{"requires", Json::array({"D:base"})}})}});
    auto d = package("D", {{"base", interface_component()}});
    a.requirements={{"B",nullptr},{"C",nullptr}}; b.requirements={{"D",nullptr}};c.requirements={{"D",nullptr}};
    auto graph = dependency_graph({a, b, c, d}, {"A:root"});
    assert(graph);
    assert(graph->at("nodes").size() == 4);
    assert(graph->at("edges").size() == 4);
    assert(graph->at("roots").size() == 1);
    assert(graph->at("edges")[0].at("kind") == "requires");
}

void config_and_scopes() {
    auto base = package("Base", {{"api", interface_component()}});
    auto dep = package("Dep", {{"all", interface_component({
        {"requires", Json::array({"Base:api@@"})},
        {"compile_requires", Json::array({"Base:api@@"})},
        {"link_requires", Json::array({"Base:api@@"})},
        {"dyld_requires", Json::array({"Base:api@@"})}})}});
    auto root = package("App", {{"app", interface_component({
        {"requires", Json::array({"Dep:all@debug"})}})}});
    root.requirements={{"Dep",nullptr}};dep.requirements={{"Base",nullptr}};
    ResolveOptions options;
    options.preferences = {"release", "debug"};
    auto graph = dependency_graph({root, dep, base}, {"App:app@release"}, options);
    assert(graph);
    bool saw_debug = false, saw_release = false, compile = false, link = false, runtime = false;
    for (const auto& node : graph->at("nodes")) {
        if (node.at("package") == "Dep") saw_debug = node.at("configuration") == "debug";
        if (node.at("package") == "App") saw_release = node.at("configuration") == "release";
    }
    for (const auto& edge : graph->at("edges")) {
        const auto kind = edge.at("kind").get<string>();
        compile |= kind == "compile_requires";
        link |= kind == "link_requires";
        runtime |= kind == "dyld_requires";
    }
    assert(saw_debug && saw_release && compile && link && runtime);
}

void errors_are_not_graphs() {
    auto root = package("App", {{"app", interface_component({{"requires", Json::array({"Missing:thing"})}})}});
    root.requirements={{"Missing",nullptr}};
    auto graph = dependency_graph({root}, {"App:app"});
    assert(!graph);
    assert(graph.error().code == "cps-missing-package");
}
} // namespace

int main(int argc,char** argv) {
    if(argc>1){
        std::vector<Package> packages;
        for(int i=1;i<argc;++i){
            std::ifstream data(argv[i]);Json j;data>>j;
            auto p=parse_package(j,fs::absolute(argv[i]));assert(p);packages.push_back(std::move(*p));
        }
        auto graph=dependency_graph(packages,{"Root"});assert(graph);std::cout<<graph->dump()<<'\n';return 0;
    }
    diamond_graph();
    config_and_scopes();
    errors_are_not_graphs();
}
