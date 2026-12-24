// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_bundle.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx::model::capnp::schema {
namespace {

BundleError failure(BundleErrorKind kind, std::string identity,
                    std::string message, Location location = {}) {
    return {kind, std::move(identity), location, std::move(message)};
}

bool valid_spelling(std::string_view path) {
    return !path.empty() && path.find('\\') == std::string_view::npos &&
           path.find(':') == std::string_view::npos &&
           path.find('\0') == std::string_view::npos;
}

// Both base and root are normalized absolute paths, and base lies in root.
// Absolute input must start at root on a component boundary. Processing each
// component separately prevents traversal outside root even temporarily.
std::expected<std::string, BundleError> normalize(
    std::string_view base, std::string_view path, std::string_view root) {
    auto invalid = [&] {
        return std::unexpected(failure(BundleErrorKind::invalid_path,
            std::string(path), "Invalid logical path or path outside bundle root"));
    };
    if (!valid_spelling(path)) return invalid();

    std::string result;
    if (path.front() == '/') {
        if (root == "/") {
            result = "/";
            path.remove_prefix(1);
        } else {
            if (!path.starts_with(root) ||
                (path.size() > root.size() && path[root.size()] != '/'))
                return invalid();
            result = root;
            path.remove_prefix(root.size());
        }
    } else {
        result = base;
    }

    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto part = path.substr(0, slash);
        if (part == "..") {
            if (result == root) return invalid();
            const auto last = result.rfind('/');
            result.resize(last == 0 ? 1 : last);
        } else if (!part.empty() && part != ".") {
            if (result != "/") result += '/';
            result.append(part);
        }
        if (slash == std::string_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    return result;
}

std::string parent_directory(std::string_view path) {
    const auto slash = path.rfind('/');
    return std::string(path.substr(0, slash == 0 ? 1 : slash));
}

} // namespace

std::expected<CapnpSchemaBundle, BundleError> CapnpSchemaBundle::create(
    std::string root, std::vector<BundleSource> sources) {
    if (root.empty() || root.front() != '/')
        return std::unexpected(failure(BundleErrorKind::invalid_path,
            root, "Bundle root must be an absolute logical path"));
    auto normalized_root = normalize("/", root, "/");
    if (!normalized_root) return std::unexpected(normalized_root.error());
    CapnpSchemaBundle bundle(std::move(*normalized_root));
    for (auto& source : sources) {
        auto name = bundle.identity(source.name);
        if (!name) return std::unexpected(name.error());
        if (*name == bundle.root_)
            return std::unexpected(failure(BundleErrorKind::invalid_path,
                *name, "Source identity must name a file within the bundle root"));
        auto [it, inserted] = bundle.sources_.try_emplace(*name, std::move(source.text));
        if (!inserted)
            return std::unexpected(failure(BundleErrorKind::duplicate_identity,
                it->first, "Duplicate normalized source identity"));
    }
    return bundle;
}

std::expected<std::string, BundleError> CapnpSchemaBundle::identity(
    std::string_view name) const {
    return normalize(root_, name, root_);
}

std::expected<ImportSource, BundleError> CapnpSchemaBundle::resolve(
    std::string_view key, std::string_view containing_source) const {
    auto containing = identity(containing_source);
    if (!containing) return std::unexpected(containing.error());
    if (*containing != containing_source || *containing == root_)
        return std::unexpected(failure(BundleErrorKind::invalid_path,
            std::string(containing_source), "Containing source must be a normalized absolute identity"));
    if (key.empty() || key.front() == '/')
        return std::unexpected(failure(BundleErrorKind::invalid_path,
            std::string(key), "Import must be a relative logical path"));

    auto name = normalize(parent_directory(*containing), key, root_);
    if (!name) return std::unexpected(name.error());
    const auto it = sources_.find(*name);
    if (it == sources_.end())
        return std::unexpected(failure(BundleErrorKind::missing_source,
            *name, "Schema source not found: " + *name));
    return ImportSource{it->first, it->second};
}

ImportSourceLoader CapnpSchemaBundle::loader() const {
    return [bundle = *this](std::string_view key, std::string_view containing)
        -> std::expected<ImportSource, Error> {
        auto source = bundle.resolve(key, containing);
        if (!source) return std::unexpected(Error{source.error().location, source.error().message});
        return std::move(*source);
    };
}

std::expected<ImportGraph, BundleError> CapnpSchemaBundle::parse_graph(
    std::string_view root_name, ImportGraphLimits limits) const {
    auto root_id = identity(root_name);
    if (!root_id) return std::unexpected(root_id.error());
    const auto root_it = sources_.find(*root_id);
    if (root_it == sources_.end())
        return std::unexpected(failure(BundleErrorKind::missing_source,
            *root_id, "Schema source not found: " + *root_id));

    // Walk the parsed imports to retain typed failures across the native
    // graph API's Error boundary. The native graph builder remains responsible
    // for constructing the returned graph and its alias tables.
    struct Frame {
        std::string identity;
        Document document;
        std::size_t next_import = 0;
    };
    enum class Visit { active, complete };
    std::unordered_map<std::string, Visit> visits;
    std::vector<Frame> stack;
    std::size_t bytes = 0;

    auto enter = [&](const std::string& id, const std::string& source,
                     Location location) -> std::expected<void, BundleError> {
        if (stack.size() > limits.max_depth || visits.size() >= limits.max_files ||
            source.size() > limits.max_bytes - bytes)
            return std::unexpected(failure(BundleErrorKind::limit_exceeded,
                id, "Import graph limit exceeded", location));
        auto document = parse(source, limits.parse_limits);
        if (!document)
            return std::unexpected(failure(BundleErrorKind::parse_error,
                id, document.error().message, document.error().location));
        bytes += source.size();
        visits.emplace(id, Visit::active);
        stack.push_back(Frame{id, std::move(*document), 0});
        return {};
    };

    auto started = enter(root_it->first, root_it->second, {});
    if (!started) return std::unexpected(started.error());
    while (!stack.empty()) {
        auto& frame = stack.back();
        if (frame.next_import == frame.document.imports.size()) {
            visits.at(frame.identity) = Visit::complete;
            stack.pop_back();
            continue;
        }
        const auto& imp = frame.document.imports[frame.next_import++];
        auto target = resolve(imp.path, frame.identity);
        if (!target) {
            auto error = target.error();
            error.location = imp.location;
            return std::unexpected(std::move(error));
        }
        const auto seen = visits.find(target->identity);
        if (seen != visits.end()) {
            if (seen->second == Visit::active)
                return std::unexpected(failure(BundleErrorKind::cycle,
                    target->identity, "Import cycle to " + target->identity, imp.location));
            continue;
        }
        const auto location = imp.location;
        auto entered = enter(target->identity, target->text, location);
        if (!entered) return std::unexpected(entered.error());
    }

    auto graph = parse_import_graph(*root_id, root_it->second, loader(), limits);
    if (!graph)
        return std::unexpected(failure(BundleErrorKind::graph_error,
            *root_id, graph.error().message, graph.error().location));
    return std::move(*graph);
}

} // namespace cx::model::capnp::schema
