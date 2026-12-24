// SPDX-License-Identifier: Apache-2.0
#include "msvc_incremental.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace cx::msvc {
namespace {
using Files = std::map<std::string, FileObservation>;

Files index_inputs(const ActionObservation& action) {
    Files result;
    for (const auto& file : action.inputs) result[file.path] = file;
    return result;
}

std::set<std::string> source_set(const ActionObservation& action) {
    return {action.sources.begin(), action.sources.end()};
}

void add(std::vector<std::string>& reasons, const char* reason) {
    reasons.emplace_back(reason);
}
} // namespace

IncrementalDecision compare(const std::optional<ActionObservation>& previous,
                            const ActionObservation& current) {
    IncrementalDecision result;
    if (!previous) {
        add(result.reasons, "no_previous");
        result.rebuild = true;
        return result;
    }

    const auto& old = *previous;
    if (!old.successful) add(result.reasons, "prior_unsuccessful");
    if (old.toolset != current.toolset || old.sdk != current.sdk)
        add(result.reasons, "compiler_identity_changed");
    if (old.target != current.target || old.configuration != current.configuration ||
        old.runtime != current.runtime)
        add(result.reasons, "configuration_changed");
    if (old.argv != current.argv || old.environment != current.environment) add(result.reasons, "options_changed");

    const Files before = index_inputs(old);
    const Files after = index_inputs(current);
    const auto old_sources = source_set(old);
    const auto new_sources = source_set(current);
    bool source_added = false, source_removed = false;
    bool dependency_added = false, dependency_removed = false;
    bool mtime_changed = false, size_changed = false;

    for (const auto& [path, file] : after) {
        const auto it = before.find(path);
        if (it == before.end()) {
            (new_sources.count(path) ? source_added : dependency_added) = true;
            continue;
        }
        if (it->second.exists != file.exists || it->second.mtime_ticks != file.mtime_ticks)
            mtime_changed = true;
        if (it->second.exists != file.exists || it->second.size != file.size)
            size_changed = true;
    }
    for (const auto& [path, file] : before) {
        (void)file;
        if (!after.count(path))
            (old_sources.count(path) ? source_removed : dependency_removed) = true;
    }
    if (source_added) add(result.reasons, "source_added");
    if (source_removed) add(result.reasons, "source_removed");
    if (dependency_added) add(result.reasons, "dependency_added");
    if (dependency_removed) add(result.reasons, "dependency_removed");
    if (mtime_changed) add(result.reasons, "input_mtime_changed");
    if (size_changed) add(result.reasons, "input_size_changed");

    const bool missing_output = std::any_of(current.outputs.begin(), current.outputs.end(),
                                             [](const FileObservation& f) { return !f.exists; });
    if (missing_output) add(result.reasons, "output_missing");
    result.rebuild = !result.reasons.empty();
    return result;
}

Json to_json(const ActionObservation& observation) {
    if (!observation.successful) throw std::invalid_argument("only successful observations can be serialized");
    Json value;
    value["toolset"] = observation.toolset;
    value["sdk"] = observation.sdk;
    value["target"] = observation.target;
    value["configuration"] = observation.configuration;
    value["runtime"] = observation.runtime;
    value["argv"] = Json::array();
    value["environment"] = observation.environment;
    for (const auto& arg : observation.argv) value["argv"].push_back(arg);
    auto files_json = [](const std::vector<FileObservation>& files) {
        Json array = Json::array();
        for (const auto& file : files) {
            Json item;
            item["path"] = file.path;
            item["exists"] = file.exists;
            item["size"] = file.size;
            item["mtime_ticks"] = file.mtime_ticks;
            array.push_back(std::move(item));
        }
        return array;
    };
    value["inputs"] = files_json(observation.inputs);
    value["outputs"] = files_json(observation.outputs);
    value["sources"] = Json::array();
    for (const auto& source : observation.sources) value["sources"].push_back(source);
    value["successful"] = true;
    return value;
}

} // namespace cx::msvc
