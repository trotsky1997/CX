// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_codegen_index.hpp"

#include <cassert>
#include <expected>
#include <string>
#include <string_view>

using namespace cx::model::capnp::schema;

namespace {
ImportSourceLoader loader_for(std::string_view key, std::string_view) {
    if (key == "leaf.capnp")
        return ImportSource{"leaf.capnp", "@0x2; struct Leaf { value @0 :UInt32; }"};
    if (key == "middle.capnp")
        return ImportSource{"middle.capnp", "@0x3; using Leaf = import \"leaf.capnp\"; struct Middle { leaf @0 :Leaf.Leaf; }"};
    return ImportSource{"root.capnp", "@0x1; using Middle = import \"middle.capnp\"; struct Root { middle @0 :Middle.Middle; }"};
}

void plan_is_dependency_first_and_owning() {
    auto graph = parse_import_graph("root.capnp",
        "@0x1; using Middle = import \"middle.capnp\"; struct Root { value @0 :UInt32; }",
        loader_for);
    assert(graph);
    auto index = build_codegen_index(*graph);
    assert(index);
    assert(index->root_identity == "root.capnp");
    assert(index->files.size() == 3);
    assert(index->files[0].identity == "leaf.capnp");
    assert(index->files[1].identity == "middle.capnp");
    assert(index->files[2].identity == "root.capnp");
    assert(index->files[1].dependencies.size() == 1);
    assert(index->files[1].dependencies[0] == "leaf.capnp");
    assert(index->files[2].dependencies.size() == 1);
    assert(index->files[2].dependencies[0] == "middle.capnp");
    assert(index->files[0].module_name == "cx::generated::leaf_capnp");
    assert(index->files[0].header_name == "leaf_capnp.hpp");
    assert(index->files[0].generated_source);
    assert(index->files[0].generated_source->find("struct Leaf") != std::string::npos);
}

void rejects_colliding_outputs() {
    ImportGraph graph;
    graph.root_identity = "a-b.capnp";
    ImportNode first;
    first.identity = "a-b.capnp";
    first.document.file_id = 1;
    ImportNode second;
    second.identity = "a_b.capnp";
    second.document.file_id = 2;
    graph.nodes.push_back(std::move(first));
    graph.nodes.push_back(std::move(second));
    auto index = build_codegen_index(graph);
    assert(!index);
    assert(index.error().message.find("Duplicate generated") != std::string::npos);
}

void rejects_cycles_in_manually_assembled_graphs() {
    ImportGraph graph;
    graph.root_identity = "a.capnp";
    ImportNode a;
    a.identity = "a.capnp";
    a.imports.push_back(ImportEdge{"B", "b.capnp", "b.capnp", {}});
    ImportNode b;
    b.identity = "b.capnp";
    b.imports.push_back(ImportEdge{"A", "a.capnp", "a.capnp", {}});
    graph.nodes.push_back(std::move(a));
    graph.nodes.push_back(std::move(b));
    auto index = build_codegen_index(graph);
    assert(!index);
    assert(index.error().message.find("cycle") != std::string::npos);
}

void generation_errors_are_attached_to_the_file() {
    ImportGraph graph;
    graph.root_identity = "generic.capnp";
    ImportNode node;
    node.identity = graph.root_identity;
    node.document.file_id = 1;
    Declaration declaration;
    declaration.kind = Kind::structure;
    declaration.name = "Box";
    declaration.generic_parameters.push_back("T");
    node.document.declarations.push_back(std::move(declaration));
    graph.nodes.push_back(std::move(node));
    auto index = build_codegen_index(graph);
    assert(index);
    assert(index->files.size() == 1);
    assert(!index->files[0].generated_source);
    assert(index->files[0].generation_error.has_value());
}
} // namespace

int main() {
    plan_is_dependency_first_and_owning();
    rejects_colliding_outputs();
    rejects_cycles_in_manually_assembled_graphs();
    generation_errors_are_attached_to_the_file();
}
