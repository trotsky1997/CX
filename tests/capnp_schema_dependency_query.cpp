// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_schema_dependency_query.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <utility>

namespace {
using namespace cx::model::capnp::schema;

ImportNode make_node(std::string identity, std::string source) {
    auto document = parse(source);
    assert(document.has_value());
    return {std::move(identity), std::move(source), std::move(*document), {}};
}

ImportGraph make_graph() {
    ImportGraph graph;
    graph.root_identity = "root";
    graph.nodes.push_back(make_node("root", R"capnp(
@0xabcdefabcdefabcd;
using Other = import "other.capnp";
struct Root {
  first @0 : Other.Item;
  many @1 : List(Other.Item);
  missing @2 : Other.Absent;
  self @3 : Root;
  number @4 : UInt32;
  struct Nested {
    value @0 : Other.Item;
  }
}
struct Unrelated {
  value @0 : Text;
}
)capnp"));
    graph.nodes.push_back(make_node("other", R"capnp(
@0xbcdefabcdefabcde;
using Back = import "root.capnp";
struct Item {
  parent @0 : Back.Root;
  status @1 : Status;
  enum Status {
    ready @0;
  }
}
)capnp"));
    graph.aliases["root"]["Other"] = 1;
    graph.aliases["other"]["Back"] = 0;
    graph.nodes[0].imports.push_back({"Other", "other.capnp", "other", {}});
    graph.nodes[1].imports.push_back({"Back", "root.capnp", "root", {}});
    return graph;
}

void query_references_and_cycles() {
    auto graph = make_graph();
    auto query = query_declaration_dependencies(graph, 0, "Root");
    assert(query.has_value());
    assert(query->root.qualified_name == "Root");
    assert(query->declarations.size() == 3);
    assert(query->references.size() == 6);
    const auto& refs = query->references;
    assert(refs[0].field_name == "first");
    assert(refs[0].target && refs[0].target->origin == "other");
    assert(refs[0].target->qualified_name == "Item");
    assert(refs[1].field_name == "many");
    assert(refs[1].argument_path == std::vector<std::size_t>{0});
    assert(refs[2].kind == DependencyReferenceKind::unresolved);
    assert(refs[2].name == "Other.Absent" && refs[2].error);
    assert(refs[3].cycle && refs[3].target);
    assert(refs[4].cycle && refs[4].target->qualified_name == "Root");
    assert(refs[5].target && refs[5].target->qualified_name == "Item.Status");
    assert(refs[5].target->path.indices == (std::vector<std::size_t>{0, 0}));
}

void query_exact_paths() {
    auto graph = make_graph();
    auto nested = query_declaration_dependencies(graph, 0, "Root.Nested");
    auto indexed = query_declaration_dependencies(graph, 0, DeclarationPath{{0, 0}});
    assert(nested && indexed);
    assert(nested->root.qualified_name == "Root.Nested");
    assert(indexed->root.qualified_name == nested->root.qualified_name);
    assert(nested->references.front().field_name == "value");
    assert(!query_declaration_dependencies(graph, 0, "Nested"));
    assert(!query_declaration_dependencies(graph, 0, "Other.Item"));
    assert(!query_declaration_dependencies(graph, 0, "Root."));
    assert(!query_declaration_dependencies(graph, 0, "Root..Nested"));
    assert(!query_declaration_dependencies(graph, 2, "Root"));
    assert(!query_declaration_dependencies(graph, 0, DeclarationPath{}));
    assert(!query_declaration_dependencies(graph, 0, DeclarationPath{{0, 99}}));
}

void results_own_their_data() {
    auto result = [] {
        auto graph = make_graph();
        return query_declaration_dependencies(graph, 0, "Root");
    }();
    assert(result);
    assert(result->root.origin == "root");
    assert(result->references.front().target->origin == "other");
    assert(result->references[2].error.has_value());
}

void query_unresolved_without_alias() {
    auto graph = make_graph();
    graph.aliases.erase("root");
    auto result = query_declaration_dependencies(graph, 0, "Root");
    assert(result);
    assert(result->declarations.size() == 1);
    assert(result->references.size() == 4);
    assert(result->references[0].kind == DependencyReferenceKind::unresolved);
    assert(result->references[1].kind == DependencyReferenceKind::unresolved);
    assert(result->references[3].cycle);
}

void query_generic_arguments() {
    ImportGraph graph;
    graph.root_identity = "generic";
    graph.nodes.push_back(make_node("generic", R"capnp(
@0xabcdefabcdefabcd;
struct Box(T) {
  value @0 : T;
}
struct Item {
  value @0 : Text;
}
struct Container {
  boxed @0 : Box(List(Item));
}
)capnp"));
    auto result = query_declaration_dependencies(graph, 0, "Container");
    assert(result);
    assert(result->declarations.size() == 3);
    assert(result->references.size() == 3);
    assert(result->references[0].target->qualified_name == "Box");
    assert(result->references[1].target->qualified_name == "Item");
    assert(result->references[1].argument_path == (std::vector<std::size_t>{0, 0}));
    assert(result->references[2].kind == DependencyReferenceKind::generic_parameter);
    assert(result->references[2].name == "T");
}
void query_interface_reference_source_roles() {
    auto owned=[] {
        ImportGraph graph;
        graph.root_identity="roles";
        graph.nodes.push_back(make_node("roles",R"capnp(@1;
struct Item {}
interface Base {}
interface Service extends(Base) {
    exchange @7 (same :List(Item), other :Missing) -> (same :List(Item));
}
)capnp"));
        return query_declaration_dependencies(graph,0,"Service");
    }();
    assert(owned && owned->references.size()==4);
    const auto& base=owned->references[0];
    assert(base.source_kind==DependencySourceKind::interface_base && base.field_index==0 &&
           base.target && base.target->qualified_name=="Base");
    assert(!base.method_ordinal && !base.method_member_index);
    const auto& input=owned->references[1];
    const auto& missing=owned->references[2];
    const auto& output=owned->references[3];
    assert(input.field_name=="exchange.same" && output.field_name==input.field_name);
    assert(input.source_kind==DependencySourceKind::method_parameter &&
           output.source_kind==DependencySourceKind::method_result);
    assert(input.field_index==0 && output.field_index==0 && input.method_ordinal==7 && output.method_ordinal==7);
    assert(input.method_member_index==0 && output.method_member_index==0);
    assert(input.argument_path==std::vector<std::size_t>{0} && output.argument_path==input.argument_path);
    assert(input.target && output.target && input.target->qualified_name=="Item" && output.target->qualified_name=="Item");
    assert(missing.source_kind==DependencySourceKind::method_parameter && missing.method_ordinal==7 &&
           missing.method_member_index==1 && missing.kind==DependencyReferenceKind::unresolved && missing.error);
    auto graph=make_graph();
    auto fields=query_declaration_dependencies(graph,0,"Root");
    assert(fields && fields->references.front().source_kind==DependencySourceKind::field &&
           !fields->references.front().method_ordinal && !fields->references.front().method_member_index);
    std::cout << "PASS Capnp dependency source roles distinguish same-named method input/output\n";
}

} // namespace

int main() {
    query_references_and_cycles();
    query_exact_paths();
    results_own_their_data();
    query_unresolved_without_alias();
    query_generic_arguments();
    query_interface_reference_source_roles();
}
