// SPDX-License-Identifier: Apache-2.0
#include "cps_dependency_component_selection.hpp"

#include <algorithm>
#include <utility>

namespace cx::cps {
namespace {

NativeAbiResult unknown_evidence(string reason) {
    NativeAbiResult result;
    result.reasons.push_back(std::move(reason));
    return result;
}

DependencyComponentEvidence evaluate_candidate(
    const std::vector<Package>& packages,
    const DependencyComponentCandidate& candidate,
    const Json& target,
    const ResolveOptions& options) {
    DependencyComponentEvidence evidence;
    evidence.candidate = candidate;
    if (candidate.package.empty() || candidate.component.empty() || candidate.request.empty()) {
        evidence.abi = unknown_evidence("Candidate identity or resolver request is missing");
        return evidence;
    }

    auto request = parse_component(candidate.request);
    if (!request) {
        evidence.abi = unknown_evidence("Candidate resolver request is malformed");
        evidence.resolution_error = request.error();
        return evidence;
    }
    if (request->package != candidate.package || request->component != candidate.component) {
        evidence.abi = unknown_evidence("Resolver request does not identify the candidate component");
        return evidence;
    }

    const Package* package = nullptr;
    for (const auto& entry : packages) {
        if (entry.name != candidate.package) continue;
        if (package) {
            evidence.abi = unknown_evidence("Candidate package name is ambiguous");
            return evidence;
        }
        package = &entry;
    }
    if (!package) {
        evidence.abi = unknown_evidence("Candidate package was not supplied");
        return evidence;
    }

    auto selected = select_component(*package, candidate.component,
                                     options.preferences, candidate.configuration);
    if (!selected) {
        evidence.abi = unknown_evidence("Candidate component could not be selected");
        evidence.resolution_error = selected.error();
        return evidence;
    }
    if (!candidate.configuration.empty() && selected->configuration != candidate.configuration) {
        evidence.abi = unknown_evidence("Requested component configuration was not selected");
        return evidence;
    }

    if (!request->configuration.empty() && request->configuration != selected->configuration) {
        evidence.abi = unknown_evidence("Resolver request configuration differs from selected component");
        return evidence;
    }

    evidence.abi = native_abi_compatibility(selected->attributes, target);
    if (evidence.abi.status == NativeAbiStatus::incompatible) return evidence;

    ResolveOptions local = options;
    if (!selected->configuration.empty()) {
        const auto& config = selected->configuration;
        local.preferences.erase(std::remove(local.preferences.begin(), local.preferences.end(), config),
                                local.preferences.end());
        local.preferences.insert(local.preferences.begin(), config);
    }
    auto resolved = resolve(packages, Strings{candidate.request}, local);
    if (!resolved) {
        evidence.resolution_error = resolved.error();
        if (evidence.abi.status != NativeAbiStatus::unknown) {
            evidence.abi.status = NativeAbiStatus::unknown;
        }
        evidence.abi.reasons.push_back("Component dependency resolution failed");
        return evidence;
    }
    evidence.resolution = std::move(*resolved);
    return evidence;
}

} // namespace

DependencyComponentSelection select_dependency_component(
    const std::vector<Package>& packages,
    const std::vector<DependencyComponentCandidate>& candidates,
    const Json& target,
    const ResolveOptions& options) {
    DependencyComponentSelection result;
    bool unknown = candidates.empty();
    for (const auto& candidate : candidates) {
        auto evidence = evaluate_candidate(packages, candidate, target, options);
        if (evidence.abi.status == NativeAbiStatus::compatible && evidence.resolution) {
            if (!result.index) result.index = result.candidates.size();
        } else if (evidence.abi.status == NativeAbiStatus::unknown) {
            unknown = true;
        }
        result.candidates.push_back(std::move(evidence));
    }
    result.status = result.index ? NativeAbiStatus::compatible
                  : unknown ? NativeAbiStatus::unknown : NativeAbiStatus::incompatible;
    return result;
}

} // namespace cx::cps
