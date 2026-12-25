// SPDX-License-Identifier: Apache-2.0
#include "capnp_codegen_index.hpp"

#include "capnp_schema_codegen.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <set>
#include <unordered_map>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

Error index_error(std::string message) {
    return Error{Location{}, std::move(message)};
}

bool identifier_start(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool identifier_continue(unsigned char c) {
    return identifier_start(c) || (c >= '0' && c <= '9');
}

std::string identity_component(std::string_view identity) {
    std::string result;
    result.reserve(identity.size());
    bool separator = false;
    for (unsigned char c : identity) {
        if (identifier_continue(c)) {
            if (separator && !result.empty() && result.back() != '_') result.push_back('_');
            result.push_back(static_cast<char>(c));
            separator = false;
        } else {
            separator = true;
        }
    }
    while (!result.empty() && result.back() == '_') result.pop_back();
    if (result.empty()) result = "schema";
    if (!identifier_start(static_cast<unsigned char>(result.front()))) result.insert(result.begin(), '_');
    return result;
}

bool valid_qualified_identifier(std::string_view name) {
    while (!name.empty()) {
        const auto end = name.find("::");
        const auto part = name.substr(0, end);
        if (part.empty() || !identifier_start(static_cast<unsigned char>(part.front())))
            return false;
        for (unsigned char c : part.substr(1))
            if (!identifier_continue(c)) return false;
        if (end == std::string_view::npos) return true;
        name.remove_prefix(end + 2);
    }
    return false;
}

} // namespace

std::expected<CodegenIndex, Error> build_codegen_index(const ImportGraph& graph,
                                                        CodegenIndexOptions options) {
    if (graph.nodes.empty()) return std::unexpected(index_error("Import graph has no nodes"));
    if (!valid_qualified_identifier(options.cpp_namespace))
        return std::unexpected(index_error("C++ namespace must be a qualified identifier"));

    std::unordered_map<std::string, std::size_t> node_by_identity;
    node_by_identity.reserve(graph.nodes.size());
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        const auto& node = graph.nodes[i];
        if (node.identity.empty()) return std::unexpected(index_error("Import graph contains an empty identity"));
        if (!node_by_identity.emplace(node.identity, i).second)
            return std::unexpected(index_error("Import graph contains duplicate identity: " + node.identity));
    }
    if (!node_by_identity.contains(graph.root_identity))
        return std::unexpected(index_error("Import graph root identity is missing: " + graph.root_identity));

    struct Names { std::string module; std::string header; };
    std::vector<Names> names(graph.nodes.size());
    std::set<std::string> modules;
    std::set<std::string> headers;
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        const auto component = identity_component(graph.nodes[i].identity);
        names[i].module = options.cpp_namespace + "::" + component;
        names[i].header = component + ".hpp";
        if (!modules.insert(names[i].module).second)
            return std::unexpected(index_error("Duplicate generated module name: " + names[i].module));
        if (!headers.insert(names[i].header).second)
            return std::unexpected(index_error("Duplicate generated header name: " + names[i].header));
    }

    std::vector<std::vector<std::size_t>> dependencies(graph.nodes.size());
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        for (const auto& edge : graph.nodes[i].imports) {
            auto target = node_by_identity.find(edge.target_identity);
            if (target == node_by_identity.end())
                return std::unexpected(Error{edge.location, "Import target is absent from graph: " + edge.target_identity});
            dependencies[i].push_back(target->second);
        }
        std::sort(dependencies[i].begin(), dependencies[i].end(), [&](std::size_t a, std::size_t b) {
            return graph.nodes[a].identity < graph.nodes[b].identity;
        });
        dependencies[i].erase(std::unique(dependencies[i].begin(), dependencies[i].end()), dependencies[i].end());
    }

    // Visit dependency edges first. The sorted node traversal makes tie order
    // independent of graph storage order.
    std::vector<std::size_t> sorted_nodes(graph.nodes.size());
    for (std::size_t i = 0; i < sorted_nodes.size(); ++i) sorted_nodes[i] = i;
    std::sort(sorted_nodes.begin(), sorted_nodes.end(), [&](std::size_t a, std::size_t b) {
        return graph.nodes[a].identity < graph.nodes[b].identity;
    });
    std::vector<unsigned char> state(graph.nodes.size(), 0);
    std::vector<std::size_t> depth(graph.nodes.size(), 0);
    std::vector<std::size_t> order;
    order.reserve(graph.nodes.size());
    std::function<bool(std::size_t)> visit = [&](std::size_t current) {
        if (state[current] == 2) return true;
        if (state[current] == 1) return false;
        state[current] = 1;
        for (std::size_t dependency : dependencies[current]) {
            if (!visit(dependency)) return false;
            depth[current] = std::max(depth[current], depth[dependency] + 1);
        }
        state[current] = 2;
        order.push_back(current);
        return true;
    };
    for (std::size_t node : sorted_nodes) {
        if (!visit(node))
            return std::unexpected(index_error("Import graph contains a cycle involving: " + graph.nodes[node].identity));
    }

    // Distinct branches at the same dependency depth use identity order,
    // regardless of which root or sibling first visited them.
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (depth[a] != depth[b]) return depth[a] < depth[b];
        return graph.nodes[a].identity < graph.nodes[b].identity;
    });

    CodegenIndex result;
    result.root_identity = graph.root_identity;
    result.files.reserve(order.size());
    for (std::size_t index : order) {
        const auto& node = graph.nodes[index];
        CodegenFile file;
        file.identity = node.identity;
        file.module_name = names[index].module;
        file.header_name = names[index].header;
        file.dependencies.reserve(dependencies[index].size());
        for (std::size_t dependency : dependencies[index])
            file.dependencies.push_back(graph.nodes[dependency].identity);

        auto generated = generate_cpp(node.document, file.module_name);
        if (generated && generated->size() > options.max_output_bytes) {
            file.generation_error = Error{Location{}, "Generated source exceeds configured output limit"};
            file.generated_source = std::unexpected(*file.generation_error);
        } else {
            if (!generated) file.generation_error = generated.error();
            file.generated_source = std::move(generated);
        }
        result.files.push_back(std::move(file));
    }
    return result;
}

} // namespace cx::model::capnp::schema
