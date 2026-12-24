// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

struct RuntimePlanOptions {
    Path destination_directory;
    string configuration;
    Json target = Json::object();
    bool windows = false;
};

struct RuntimeFile {
    Path source;
    Path destination;
};

struct RuntimePlan {
    string configuration;
    Json target = Json::object();
    std::vector<RuntimeFile> files;
    std::vector<Path> search_directories;
};

// Builds a value-only deployment plan from resolved Usage::runtime_files.
// Sources remain absolute installed paths; destinations are relative to the
// explicitly supplied destination directory.
Result<RuntimePlan> runtime_plan(const Usage&, const RuntimePlanOptions&);

} // namespace cx::cps
