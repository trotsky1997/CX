// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"

#include <cstdint>
#include <optional>
#include <map>
#include <string>
#include <vector>

namespace cx::msvc {

struct FileObservation {
    std::string path;
    bool exists = false;
    std::uint64_t size = 0;
    std::int64_t mtime_ticks = 0;
};

struct ActionObservation {
    std::string toolset;
    std::string sdk;
    std::string target;
    std::string configuration;
    std::string runtime;
    std::vector<std::string> argv;
    std::map<std::string, std::string> environment;
    std::vector<FileObservation> inputs;
    std::vector<FileObservation> outputs;
    // Paths in inputs that are translation-unit sources. Other inputs are dependencies.
    std::vector<std::string> sources;
    bool successful = true;
};

struct IncrementalDecision {
    bool rebuild = false;
    std::vector<std::string> reasons;
};

// Reasons are emitted in this fixed order:
// no_previous, prior_unsuccessful, compiler_identity_changed, configuration_changed,
// options_changed, source_added, source_removed, dependency_added, dependency_removed,
// input_mtime_changed, input_size_changed, output_missing.
IncrementalDecision compare(const std::optional<ActionObservation>& previous,
                            const ActionObservation& current);

// Serialize a successful observation as a JSON object; no filesystem access occurs.
Json to_json(const ActionObservation& observation);

} // namespace cx::msvc
