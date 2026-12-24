// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_dependency_query.hpp>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
namespace schema = cx::model::capnp::schema;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

schema::ImportGraph parse_graph(std::string_view source) {
    auto document = schema::parse(source);
    if (!document) throw std::runtime_error(document.error().message);
    schema::ImportGraph graph;
    graph.nodes.emplace_back();
    graph.nodes.back().document = std::move(*document);
    return graph;
}

void positive_dependencies() {
    const auto graph = parse_graph(R"capnp(
        @0xd9c8b7a695847362;
        struct Request { value @0 :Text; }
        struct Reply { request @0 :Request; }
        interface Base {}
        interface Service extends(Base) {
            call @0 (input :Request) -> (output :List(Reply));
        }
    )capnp");
    const auto result = schema::query_declaration_dependencies(graph, 0, "Service");
    require(result.has_value(), "query failed");
    require(result->root.kind == schema::Kind::interface_type, "wrong root kind");
    require(result->declarations.size() == 4, "wrong reachable declaration count");
    auto has_edge = [&](std::string_view source, std::string_view name,
                        std::string_view target) {
        return std::any_of(result->references.begin(), result->references.end(),
            [&](const auto& edge) {
                return edge.source.qualified_name == source && edge.name == name &&
                    edge.kind == schema::DependencyReferenceKind::declaration &&
                    edge.target && edge.target->qualified_name == target;
            });
    };
    require(has_edge("Service", "Base", "Base"), "missing extends edge");
    require(has_edge("Service", "Request", "Request"), "missing parameter edge");
    require(has_edge("Service", "Reply", "Reply"), "missing result edge");
    require(has_edge("Reply", "Request", "Request"), "missing field edge");
    const auto reply = std::find_if(result->references.begin(), result->references.end(),
        [](const auto& edge) { return edge.source.qualified_name == "Service" && edge.name == "Reply"; });
    require(reply != result->references.end() && reply->argument_path == std::vector<std::size_t>{0},
            "missing nested result argument path");
}

void unresolved_dependencies() {
    const auto graph = parse_graph(R"capnp(
        @0xd9c8b7a695847363;
        interface Service extends(MissingBase) {
            call @0 (input :List(MissingInput)) -> (output :MissingOutput);
        }
    )capnp");
    const auto result = schema::query_declaration_dependencies(graph, 0, "Service");
    require(result.has_value(), "unresolved references should not fail the query");
    require(result->declarations.size() == 1, "unexpected reachable declaration");
    require(result->references.size() == 3, "wrong unresolved reference count");
    for (const auto name : {"MissingBase", "MissingInput", "MissingOutput"}) {
        const auto edge = std::find_if(result->references.begin(), result->references.end(),
            [&](const auto& reference) { return reference.name == name; });
        require(edge != result->references.end(), "missing unresolved reference");
        require(edge->kind == schema::DependencyReferenceKind::unresolved &&
                !edge->target && edge->error.has_value(), "missing unresolved error");
    }
}

} // namespace

int main() {
    try {
        positive_dependencies();
        unresolved_dependencies();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
