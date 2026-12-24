// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::model::capnp::schema {

// The callback owns all returned data. identity must be a normalized logical
// name; this API never interprets it as a filesystem or network location.
struct ImportSource {
    std::string identity;
    std::string text;
};
using ImportSourceLoader = std::function<std::expected<ImportSource, Error>(
    std::string_view key, std::string_view containing_source)>;

struct ImportGraphLimits {
    std::size_t max_depth = 64; // Root is depth zero.
    std::size_t max_files = 1024; // Includes the root document.
    std::size_t max_bytes = 16 * 1024 * 1024; // Sum of unique source texts.
    ParseLimits parse_limits{};
};

struct ImportEdge {
    std::string alias;
    std::string key;
    std::string target_identity;
    Location location;
};

struct ImportNode {
    std::string identity;
    std::string source; // Retained so every parsed document has stable provenance.
    Document document;
    std::vector<ImportEdge> imports;
};

struct ImportGraph {
    std::string root_identity;
    std::vector<ImportNode> nodes; // Root first; then depth-first discovery order.
    // Alias lookup is scoped to the importing identity. Multiple aliases may
    // refer to one deduplicated target node.
    std::unordered_map<std::string, std::unordered_map<std::string, std::size_t>> aliases;

    const ImportNode* find(std::string_view identity) const noexcept;
    const ImportNode* resolve_alias(std::string_view containing_identity,
                                    std::string_view alias) const noexcept;
};

// Parse the supplied root source and recursively load its declared imports.
// Import identities are deduplicated; an edge to an active DFS identity is a
// cycle and returns Error at the import's source location.
std::expected<ImportGraph, Error> parse_import_graph(
    std::string root_identity,
    std::string root_source,
    const ImportSourceLoader& loader,
    ImportGraphLimits limits = {});

} // namespace cx::model::capnp::schema
