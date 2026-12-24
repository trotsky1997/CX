// SPDX-License-Identifier: Apache-2.0
#include "cps_runtime_plan.hpp"

#include <map>
#include <set>

namespace cx::cps {
namespace {

Error plan_error(string code, string message, Path source = {}) {
    return {std::move(code), std::move(message), std::move(source)};
}

Path normalized_absolute_source(std::string_view spelling) {
    Path source{string(spelling)};
    return source.lexically_normal();
}

string destination_key(const Path& path, bool windows) {
    string key = path.generic_string();
    if (windows) {
        for (char& ch : key) {
            if (ch == '/') ch = '\\';
            else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return key;
}

} // namespace

Result<RuntimePlan> runtime_plan(const Usage& usage, const RuntimePlanOptions& options) {
    RuntimePlan plan;
    plan.configuration = options.configuration;
    plan.target = options.target;

    std::map<string, string> destinations;
    std::set<string> seen_sources;
    std::set<string> search_directories;

    for (const auto& spelling : usage.runtime_files) {
        Path source = normalized_absolute_source(spelling);
        const string source_text = source.generic_string();
        if (!seen_sources.insert(source_text).second) continue;

        const Path basename = source.filename();
        const Path destination = options.destination_directory / basename;
        const string key = destination_key(destination, options.windows);
        const auto [it, inserted] = destinations.emplace(key, source_text);
        if (!inserted && it->second != source_text) {
            return std::unexpected(plan_error("cps-runtime-destination-conflict",
                "distinct runtime sources map to the same destination: " + destination.generic_string(), source));
        }
        plan.files.push_back({std::move(source), destination});

        const Path parent = plan.files.back().source.parent_path();
        if (!parent.empty() && search_directories.insert(parent.generic_string()).second)
            plan.search_directories.push_back(parent);
    }
    return plan;
}

} // namespace cx::cps
