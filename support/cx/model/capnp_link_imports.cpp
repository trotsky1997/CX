// SPDX-License-Identifier: Apache-2.0
#include "capnp_link_imports.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>
#include <string_view>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

using Key = std::pair<std::size_t, std::string>;

bool identifier(std::string_view s) {
    if (s.empty()) return false;
    const auto first = static_cast<unsigned char>(s.front());
    if (!(std::isalpha(first) || first == '_')) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_';
    });
}

const Declaration* named(const std::vector<Declaration>& ds, std::string_view name) {
    for (const auto& d : ds) if (d.name == name) return &d;
    return nullptr;
}

struct Linker {
    const ImportGraph& graph;
    LinkedDocument result;
    std::map<Key, std::string> names;
    std::set<std::string> used;
    std::set<std::uint64_t> ids;

    std::expected<void, Error> index(std::size_t node,
                                     const std::vector<Declaration>& ds,
                                     const std::string& original_prefix,
                                     const std::string& linked_prefix) {
        std::set<std::string> siblings;
        for (const auto& d : ds) {
            if (!identifier(d.name) || !siblings.insert(d.name).second)
                return std::unexpected(Error{d.location, "invalid or duplicate declaration: " + d.name});
            if (d.id && !ids.insert(*d.id).second)
                return std::unexpected(Error{d.location, "duplicate declaration ID: " + d.name});
            if (d.kind == Kind::enumeration && (!d.fields.empty() || !d.nested.empty()))
                return std::unexpected(Error{d.location, "unsupported enumeration contents: " + d.name});
            const auto original = original_prefix.empty() ? d.name : original_prefix + "." + d.name;
            const auto linked = linked_prefix.empty() ? names.at({node, original}) : linked_prefix + "." + d.name;
            names[{node, original}] = linked;
            result.provenance.push_back({graph.nodes[node].identity, original, linked, d.location});
            auto nested = index(node, d.nested, original, linked);
            if (!nested) return nested;
        }
        return {};
    }

    // Search the innermost lexical scope first. Once the first component is
    // found, a missing descendant is an error and cannot fall back outward.
    std::expected<ResolvedDeclaration, Error> resolve(std::size_t node,
            const std::string& scope, const std::string& name, Location loc) const {
        const auto dot = name.find('.');
        const auto head = name.substr(0, dot);
        std::string prefix = scope;
        while (!prefix.empty()) {
            const auto candidate = prefix + "." + head;
            if (names.contains({node, candidate}))
                return resolve_declaration(graph, node, prefix + "." + name, loc);
            const auto last = prefix.rfind('.');
            if (last == std::string::npos) prefix.clear();
            else prefix.resize(last);
        }
        return resolve_declaration(graph, node, name, loc);
    }

    std::expected<Type, Error> rewrite_type(std::size_t node, const std::string& scope,
                                             const Type& type, Location loc) const {
        if (type.name == "List") {
            if (type.arguments.size() != 1)
                return std::unexpected(Error{loc, "List requires exactly one item type"});
            auto item = rewrite_type(node, scope, type.arguments.front(), loc);
            if (!item) return std::unexpected(item.error());
            return Type{"List", {std::move(*item)}};
        }
        auto basic = resolve_type(graph, node, type, loc);
        if (basic && basic->primitive != PrimitiveKind::none) return type;
        if (!type.arguments.empty())
            return std::unexpected(Error{loc, "declared type cannot have arguments: " + type.name});
        auto target = resolve(node, scope, type.name, loc);
        if (!target) return std::unexpected(target.error());
        auto it = names.find({target->node_index, target->qualified_name});
        if (it == names.end())
            return std::unexpected(Error{loc, "unrepresentable declaration: " + type.name});
        return Type{it->second, {}};
    }

    std::expected<Declaration, Error> rewrite(std::size_t node, const Declaration& source,
                                               const std::string& prefix) const {
        if(!source.generic_parameters.empty()) return std::unexpected(Error{source.location,"Generic declaration must be specialized before import layout"});
        const auto original = prefix.empty() ? source.name : prefix + "." + source.name;
        Declaration out = source;
        if (prefix.empty()) out.name = names.at({node, original});
        for (auto& field : out.fields) {
            auto type = rewrite_type(node, original, field.type, field.location);
            if (!type) return std::unexpected(type.error());
            field.type = std::move(*type);
        }
        for (auto& child : out.nested) {
            auto rewritten = rewrite(node, child, original);
            if (!rewritten) return std::unexpected(rewritten.error());
            child = std::move(*rewritten);
        }
        return out;
    }

    std::expected<LinkedDocument, Error> run() {
        if (graph.nodes.empty() || graph.nodes.front().identity != graph.root_identity)
            return std::unexpected(Error{{}, "missing root node"});
        std::set<std::string> identities;
        for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
            const auto& node = graph.nodes[i];
            if (node.identity.empty() || !identities.insert(node.identity).second)
                return std::unexpected(Error{{}, "empty or duplicate document identity"});
            std::set<std::string> tops;
            for (const auto& d : node.document.declarations) {
                if (!identifier(d.name) || !tops.insert(d.name).second)
                    return std::unexpected(Error{d.location, "invalid or duplicate declaration: " + d.name});
                if (i == 0) used.insert(d.name);
            }
        }
        for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
            const auto& node = graph.nodes[i];
            const auto aliases = graph.aliases.find(node.identity);
            if (aliases != graph.aliases.end()) {
                for (const auto& [alias, target] : aliases->second) {
                    if (!identifier(alias) || target >= graph.nodes.size())
                        return std::unexpected(Error{{}, "invalid import alias: " + alias});
                    if (named(node.document.declarations, alias))
                        return std::unexpected(Error{{}, "ambiguous import alias: " + alias});
                }
            }
            for (const auto& edge : node.imports) {
                if (aliases == graph.aliases.end())
                    return std::unexpected(Error{edge.location, "missing import alias: " + edge.alias});
                const auto it = aliases->second.find(edge.alias);
                if (it == aliases->second.end() || it->second >= graph.nodes.size() ||
                    graph.nodes[it->second].identity != edge.target_identity)
                    return std::unexpected(Error{edge.location, "inconsistent import: " + edge.alias});
            }
            for (const auto& d : node.document.declarations) {
                std::string name = d.name;
                if (i != 0) {
                    const auto base = "Imported" + std::to_string(i) + "_" + d.name;
                    name = base;
                    std::size_t suffix = 0;
                    while (!used.insert(name).second) name = base + "_" + std::to_string(++suffix);
                }
                names[{i, d.name}] = std::move(name);
            }
        }
        result.document.file_id = graph.nodes.front().document.file_id;
        result.document.file_id_location = graph.nodes.front().document.file_id_location;
        for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
            auto indexed = index(i, graph.nodes[i].document.declarations, {}, {});
            if (!indexed) return std::unexpected(indexed.error());
        }
        for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
            for (const auto& d : graph.nodes[i].document.declarations) {
                auto linked = rewrite(i, d, {});
                if (!linked) return std::unexpected(linked.error());
                result.document.declarations.push_back(std::move(*linked));
            }
        }
        return std::move(result);
    }
};

} // namespace

std::expected<LinkedDocument, Error> link_import_graph(const ImportGraph& graph) {
    return Linker{graph, {}, {}, {}, {}}.run();
}

} // namespace cx::model::capnp::schema
