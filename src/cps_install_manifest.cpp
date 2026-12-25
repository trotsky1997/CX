// SPDX-License-Identifier: Apache-2.0
#include "cps_install_manifest.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace cx::cps {
namespace {

Error failure(string code, string message, const Path& source = {}) {
    return Error{std::move(code), std::move(message), source};
}

bool safe_relative(const Path& path) {
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
        return false;
    const auto spelling = path.generic_string();
    // Descriptors are published as prefix-relative portable file paths.
    // Reject foreign drive/separator spellings even when planning on POSIX.
    if (spelling.find(':') != string::npos || spelling.find('\\') != string::npos ||
        std::any_of(spelling.begin(), spelling.end(), [](unsigned char c) {
            return c < 0x20 || c == 0x7f;
        }))
        return false;
    for (const auto& part : path) {
        if (part == "..") return false;
    }
    const auto normalized = path.lexically_normal();
    return !normalized.empty() && normalized != "." && !normalized.filename().empty();
}

int kind_order(const string& kind) {
    if (kind == "base") return 0;
    if (kind == "appendix") return 1;
    if (kind == "component") return 2;
    if (kind == "link") return 3;
    if (kind == "runtime" || kind == "resource") return 4;
    if (kind == "debug") return 6;
    return 5; // module
}

string path_text(const Path& path) {
    return path.generic_string();
}

} // namespace

Result<InstallPlan> installation_plan(const InstallManifestOptions& options) {
    if (options.package.empty())
        return std::unexpected(failure("invalid-package", "Package name must not be empty."));
    if (options.prefix.empty())
        return std::unexpected(failure("invalid-prefix", "Installation prefix must not be empty."));

    Path descriptor = options.descriptor;
    if (descriptor.empty()) descriptor = Path(options.package + ".cps");
    if (!safe_relative(descriptor))
        return std::unexpected(failure("invalid-descriptor", "Descriptor destination must be a safe relative path."));

    InstallPlan plan{options.package, options.version, options.prefix, descriptor.lexically_normal(), {}};
    plan.records.reserve(options.artifacts.size());
    std::set<string> destinations;
    for (const auto& artifact : options.artifacts) {
        if (artifact.source.empty())
            return std::unexpected(failure("invalid-source", "Artifact source must not be empty."));
        if (!safe_relative(artifact.destination))
            return std::unexpected(failure("invalid-destination", "Artifact destination must be a safe relative path.", artifact.source));
        if (artifact.kind != "base" && artifact.kind != "appendix" &&
            artifact.kind != "component" && artifact.kind != "link" &&
            artifact.kind != "runtime" && artifact.kind != "resource" && artifact.kind != "module" && artifact.kind != "debug" &&
            artifact.kind != "header" && artifact.kind != "metadata" && artifact.kind != "generated" &&
            artifact.kind != "tool" && artifact.kind != "host-runtime")
            return std::unexpected(failure("invalid-kind", "Unknown installation artifact kind.", artifact.source));
        if ((artifact.kind == "component" || artifact.kind == "link" ||
             artifact.kind == "runtime" || artifact.kind == "resource" || artifact.kind == "module" || artifact.kind == "debug" ||
             artifact.kind == "header" || artifact.kind == "metadata" || artifact.kind == "generated" ||
             artifact.kind == "tool" || artifact.kind == "host-runtime") && artifact.component.empty())
            return std::unexpected(failure("missing-component", "This artifact kind requires a component name.", artifact.source));
        const auto destination = path_text(artifact.destination.lexically_normal());
        if (!destinations.insert(destination).second)
            return std::unexpected(failure("duplicate-destination", "Two artifacts use the same destination.", artifact.source));
        plan.records.push_back(InstallRecord{artifact.source, artifact.destination.lexically_normal(), artifact.kind, artifact.component});
    }

    std::sort(plan.records.begin(), plan.records.end(), [](const InstallRecord& a, const InstallRecord& b) {
        if (kind_order(a.kind) != kind_order(b.kind)) return kind_order(a.kind) < kind_order(b.kind);
        if (path_text(a.destination) != path_text(b.destination)) return path_text(a.destination) < path_text(b.destination);
        if (a.component != b.component) return a.component < b.component;
        return path_text(a.source) < path_text(b.source);
    });
    return plan;
}

Result<Json> owning_manifest(const InstallPlan& plan) {
    if (plan.package.empty() || plan.prefix.empty() || !safe_relative(plan.descriptor))
        return std::unexpected(failure("invalid-plan", "The installation plan has invalid package identity or paths."));

    Json files = Json::array();
    for (const auto& record : plan.records) {
        if (record.source.empty() || !safe_relative(record.destination))
            return std::unexpected(failure("invalid-plan", "The installation plan contains an invalid artifact path.", record.source));
        Json item = Json::object();
        item["source"] = path_text(record.source);
        item["destination"] = path_text(record.destination.lexically_normal());
        item["kind"] = record.kind;
        item["component"] = record.component;
        files.push_back(std::move(item));
    }

    Json manifest = Json::object();
    manifest["package"] = plan.package;
    manifest["version"] = plan.version;
    manifest["prefix"] = path_text(plan.prefix);
    manifest["descriptor"] = path_text(plan.descriptor.lexically_normal());
    manifest["files"] = std::move(files);
    return manifest;
}

} // namespace cx::cps
