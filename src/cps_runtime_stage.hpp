// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_runtime_plan.hpp"

namespace cx::cps {
struct RuntimeStageOptions {
    Path destination_directory;
    bool replace = false;
};

// Explicit local file delivery, not a package hook or program execution. The
// complete plan is prepared before writes: sources are existing local regular
// files (a declared source symlink is resolved), destinations must be precisely
// the named directory plus the declared source basename, and source aliases,
// linked destinations and unrequested replacement are rejected.
// I/O failures after delivery starts return an owning partial report with ok=false.
Result<Json> stage_runtime(const RuntimePlan&, const RuntimeStageOptions&);
}
