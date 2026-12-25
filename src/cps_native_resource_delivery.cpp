// SPDX-License-Identifier: Apache-2.0
#include "cps_native_resource_delivery.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <tuple>

namespace cx::cps {
namespace {

bool relative_file_path(const Path& p) {
    if (p.empty() || p.has_root_path() || p == ".") return false;
    for (const auto& part : p)
        if (part == "..") return false;
    return p.lexically_normal() != ".";
}

Path report_path(const Json& record, const char* key) {
    if (!record.contains(key) || !record.at(key).is_string())
        throw std::invalid_argument("Resource record is missing a path");
    const auto value = record.at(key).get<string>();
    if (value.empty()) throw std::invalid_argument("Resource record has an empty path");
    return Path(value).lexically_normal();
}

// Compare path components, including the root, without filesystem access.
Path beneath(const Path& file, const Path& root) {
    auto normalized_root = root.lexically_normal();
    if (normalized_root.has_relative_path() && normalized_root.filename().empty())
        normalized_root = normalized_root.parent_path();
    const auto normalized_file = file.lexically_normal();
    if (normalized_file.filename().empty())
        throw std::invalid_argument("Staged resource must name a file beneath its root");
    auto r = normalized_root.begin();
    auto f = normalized_file.begin();
    for (; r != normalized_root.end(); ++r, ++f) {
        if (f == normalized_file.end() || *r != *f)
            throw std::invalid_argument("Staged resource is outside its declared root");
    }
    Path relative;
    for (; f != normalized_file.end(); ++f) relative /= *f;
    if (!relative_file_path(relative))
        throw std::invalid_argument("Staged resource must name a file beneath its root");
    return relative;
}

bool matches(const Json& artifact, const PackageResourceBinding& binding) {
    return artifact.is_object() &&
        artifact.value("role", string{}) == "target" &&
        artifact.value("kind", string{}) == "app" &&
        artifact.value("package", string{}) == binding.package &&
        artifact.value("component", string{}) == binding.component &&
        artifact.value("node", string{}) == binding.node &&
        artifact.value("target", string{}) == binding.target &&
        artifact.value("configuration", string{}) == binding.source_configuration;
}

} // namespace

std::vector<PackageResourceDelivery> native_resource_deliveries(
    const std::vector<PackageResourceBinding>& bindings, const Json& report) {
    std::vector<PackageResourceDelivery> result;
    std::set<std::tuple<string,string,string,string>> identities;
    std::set<Path> destinations;
    for (const auto& binding : bindings) {
        if (binding.package.empty() || binding.component.empty() || binding.node.empty() ||
            binding.target.empty() || binding.source_configuration.empty() || binding.configuration.empty() ||
            !binding.staged_root.is_absolute() || !relative_file_path(binding.destination))
            throw std::invalid_argument("Invalid native resource binding");
        if (!identities.emplace(binding.package, binding.component, binding.target,
                                binding.configuration).second)
            throw std::invalid_argument("Duplicate native resource binding");
        PackageResourceDelivery delivery;
        delivery.binding = binding;
        const Json* artifact = nullptr;
        if (report.is_object() && report.contains("artifacts") && report.at("artifacts").is_array()) {
            for (const auto& candidate : report.at("artifacts")) {
                if (!matches(candidate, binding)) continue;
                if (artifact) throw std::invalid_argument("Ambiguous native application artifact");
                artifact = &candidate;
            }
        }
        if (!artifact) {
            delivery.diagnostic = "Target application artifact is unavailable";
            result.push_back(std::move(delivery));
            continue;
        }
        const Json* stage = nullptr;
        if (artifact->contains("resourceStaging")) {
            stage = &artifact->at("resourceStaging");
        } else if (report.contains("resourceStaging") && report.at("resourceStaging").is_object()) {
            const auto& staging = report.at("resourceStaging");
            if (staging.contains("applications") && staging.at("applications").is_array()) {
                for (const auto& application : staging.at("applications")) {
                    if (application.is_object() && application.value("application", string{}) == binding.node) {
                        if (stage) throw std::invalid_argument("Duplicate application staging record");
                        stage = &application;
                    }
                }
            }
        }
        if (!stage || !stage->is_object()) {
            delivery.diagnostic = "Application resource staging is unavailable";
            result.push_back(std::move(delivery));
            continue;
        }
        if (stage->value("application", binding.node) != binding.node)
            throw std::invalid_argument("Resource staging belongs to another application");
        const auto status = stage->value("state",stage->value("status", string{}));
        const bool failed = status == "failed" || status == "error" ||
            (stage->contains("ok") && stage->at("ok").is_boolean() && !stage->at("ok").get<bool>());
        if (failed) {
            delivery.state = ResourceDeliveryState::failed;
            delivery.diagnostic = "Application resource staging failed";
            result.push_back(std::move(delivery));
            continue;
        }
        const bool completed = status == "staged" || status == "complete" || status == "completed" ||
            status == "produced" || status == "committed";
        const Json* copies=stage;
        if(stage->contains("stage") && stage->at("stage").is_object()) copies=&stage->at("stage");
        const Json* files = nullptr;
        if (copies->contains("copies")) files = &copies->at("copies");
        else if (copies->contains("files")) files = &copies->at("files");
        else if (copies->contains("resources")) files = &copies->at("resources");
        if (!completed || !files || !files->is_array()) {
            delivery.diagnostic = "Completed application resource mappings are unavailable";
            result.push_back(std::move(delivery));
            continue;
        }
        for (const auto& file : *files) {
            if (!file.is_object()) throw std::invalid_argument("Invalid resource mapping");
            const auto source = report_path(file, "source");
            const auto staged = report_path(file, "destination");
            if (!source.is_absolute() || !staged.is_absolute())
                throw std::invalid_argument("Resource source and staged destination must be absolute");
            const auto destination = (binding.destination / beneath(staged, binding.staged_root)).lexically_normal();
            if (!relative_file_path(destination) || !destinations.insert(destination).second)
                throw std::invalid_argument("Duplicate or invalid package resource destination");
            delivery.copies.push_back({staged, destination, source});
        }
        std::sort(delivery.copies.begin(), delivery.copies.end(), [](const auto& a, const auto& b) {
            return a.destination < b.destination;
        });
        delivery.state = ResourceDeliveryState::complete;
        result.push_back(std::move(delivery));
    }
    return result;
}

void append_native_resource_artifacts(InstallManifestOptions& options,
    const std::vector<PackageResourceDelivery>& deliveries) {
    auto artifacts = options.artifacts;
    std::set<Path> destinations;
    for (const auto& artifact : artifacts) destinations.insert(artifact.destination.lexically_normal());
    for (const auto& delivery : deliveries) {
        if (delivery.binding.package != options.package)
            throw std::invalid_argument("Resource delivery belongs to another package");
        if (delivery.state != ResourceDeliveryState::complete)
            throw std::invalid_argument("Cannot install incomplete native resources: " + delivery.diagnostic);
        for (const auto& copy : delivery.copies) {
            const auto destination = copy.destination.lexically_normal();
            if (!relative_file_path(copy.destination) || !destinations.insert(destination).second)
                throw std::invalid_argument("Duplicate or invalid install resource destination");
            artifacts.push_back({copy.source, destination, "resource", delivery.binding.component});
        }
    }
    options.artifacts = std::move(artifacts);
}

} // namespace cx::cps
