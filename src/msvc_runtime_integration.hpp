// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx::msvc {
// A pure declaration of the files selected for the explicitly enabled run step.
Json runtime_stage_request(const Json& target);
// Runs only after a successful build, before starting its owned executable.
// A failed copy leaves the executable unstarted and preserves failure details.
Json stage_run_runtime(Json& target);
}
