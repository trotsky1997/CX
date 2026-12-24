// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_import_graph.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cx::model::capnp::schema {

// Names are logical POSIX-style paths in a caller-defined namespace.
// A bundle root is absolute, such as /schemas. Source names may be relative
// to that root or absolute within it. No filesystem access is performed.
enum class BundleErrorKind {
    invalid_path,
    duplicate_identity,
    missing_source,
    cycle,
    parse_error,
    limit_exceeded,
    graph_error
};

struct BundleError {
    BundleErrorKind kind;
    std::string identity;
    Location location;
    std::string message;
};

struct BundleSource {
    std::string name;
    std::string text;
};

class CapnpSchemaBundle {
public:
    // Owns all source names and text. Duplicate normalized names are rejected.
    static std::expected<CapnpSchemaBundle, BundleError> create(
        std::string root, std::vector<BundleSource> sources);

    const std::string& root() const noexcept { return root_; }

    // Normalize a root-relative or absolute source name without requiring
    // that the source exists.
    std::expected<std::string, BundleError> identity(std::string_view name) const;

    // Resolve a relative import against the containing source's directory.
    // The containing source must be a normalized absolute bundle identity.
    // The returned source owns its identity and text.
    std::expected<ImportSource, BundleError> resolve(
        std::string_view key, std::string_view containing_source) const;

    // The callback owns a snapshot of the bundle and remains valid after
    // this object is destroyed. Native graph errors use the existing Error.
    ImportSourceLoader loader() const;

    // Load a root source by name. Bundle failures and cycles retain their
    // typed error kinds, and import failures carry the importing location.
    std::expected<ImportGraph, BundleError> parse_graph(
        std::string_view root_name, ImportGraphLimits limits = {}) const;

private:
    explicit CapnpSchemaBundle(std::string root) : root_(std::move(root)) {}

    std::string root_;
    std::unordered_map<std::string, std::string> sources_;
};

} // namespace cx::model::capnp::schema
