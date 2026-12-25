// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_codegen_index.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <expected>
#include <string>
#include <string_view>

using namespace cx::model::capnp::schema;

namespace {
std::expected<ImportSource, Error> loader_for(std::string_view key, std::string_view) {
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

void depth_order_and_retained_generation_results() {
    auto graph = parse_import_graph("a-root.capnp",
        "@0x8000000000000001; using Left = import \"b-left.capnp\"; "
        "using Right = import \"c-right.capnp\"; struct Root { value @0 :UInt32; }",
        [](std::string_view name, std::string_view) -> std::expected<ImportSource, Error> {
            if (name == "b-left.capnp")
                return ImportSource{std::string(name), "@0x8000000000000002; using Leaf = import \"z-leaf.capnp\"; struct Left { value @0 :UInt16; }"};
            if (name == "c-right.capnp")
                return ImportSource{std::string(name), "@0x8000000000000003; using Leaf = import \"y-leaf.capnp\"; struct Right { value @0 :Text; }"};
            if (name == "z-leaf.capnp")
                return ImportSource{std::string(name), "@0x8000000000000004; struct Zed { value @0 :Bool; }"};
            if (name == "y-leaf.capnp")
                return ImportSource{std::string(name), "@0x8000000000000005; struct Why { value @0 :Int32; }"};
            return std::unexpected(Error{Location{}, "unexpected fixture import"});
        });
    assert(graph && graph->nodes.size() == 5);
    auto result = build_codegen_index(*graph);
    assert(result && result->files.size() == 5);
    std::reverse(graph->nodes.begin(), graph->nodes.end());
    auto reversed = build_codegen_index(*graph);
    assert(reversed && reversed->files.size() == 5);
    std::size_t emitted = 0, edges = 0, unsupported_imports = 0;
    const char* names[]{"y-leaf.capnp", "z-leaf.capnp", "b-left.capnp", "c-right.capnp", "a-root.capnp"};
    const char* headers[]{"y_leaf_capnp.hpp", "z_leaf_capnp.hpp", "b_left_capnp.hpp", "c_right_capnp.hpp", "a_root_capnp.hpp"};
    const char* structs[]{"struct Why", "struct Zed", "struct Left", "struct Right", "struct Root"};
    for (std::size_t i = 0; i < 5; ++i) {
        const auto& f = result->files[i];
        const auto& g = reversed->files[i];
        assert(f.identity == names[i] && f.header_name == headers[i]);
        assert(f.module_name == std::string("cx::generated::") + std::string(headers[i]).substr(0, std::string(headers[i]).size() - 4));
        assert(f.identity == g.identity && f.dependencies == g.dependencies);
        if (i < 2) {
            assert(f.generated_source && g.generated_source && *f.generated_source == *g.generated_source);
            assert(!f.generation_error && f.generated_source->find(structs[i]) != std::string::npos);
            emitted += f.generated_source->size();
        } else {
            assert(!f.generated_source && !g.generated_source && f.generation_error && g.generation_error);
            assert(f.generation_error->message == g.generation_error->message);
            assert(f.generation_error->message.find("external imports are unsupported") != std::string::npos);
            assert(f.generation_error->location.offset == g.generation_error->location.offset);
            ++unsupported_imports;
        }
        edges += f.dependencies.size();
    }
    assert(edges == 4);
    assert(result->files[2].dependencies == std::vector<std::string>{"z-leaf.capnp"});
    assert(result->files[3].dependencies == std::vector<std::string>{"y-leaf.capnp"});
    auto bounded = build_codegen_index(*graph, CodegenIndexOptions{"cx::generated", 1});
    assert(bounded && bounded->files.size() == 5);
    std::size_t rejected = 0;
    for (const auto& f : bounded->files) {
        assert(!f.generated_source && f.generation_error);
        assert(f.generation_error->message.find(f.dependencies.empty() ? "output limit" : "external imports are unsupported") != std::string::npos);
        ++rejected;
    }
    graph = std::unexpected(Error{});
    assert(result->files.front().generated_source && result->files.back().generation_error && result->root_identity == "a-root.capnp");
    std::cout << "files=5 sorted_depths=3 dependency_edges=" << edges
              << " generated_bytes=" << emitted << " retained_errors=" << rejected
              << " unsupported_imports=" << unsupported_imports
              << " repeat_order_source=1 owning_after_graph_release=1\n";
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
    depth_order_and_retained_generation_results();
    rejects_colliding_outputs();
    rejects_cycles_in_manually_assembled_graphs();
    generation_errors_are_attached_to_the_file();
}
