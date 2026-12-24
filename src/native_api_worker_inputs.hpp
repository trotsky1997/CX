// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_api.hpp"
// The host driver uses std::filesystem::path as its internal Path alias.
// Worker planning only needs HTTP and network value/stream types.
#define CX_CORE_PRELUDE_OMIT_PATH 1
#include <cx/api/worker_plan.hpp>
#undef CX_CORE_PRELUDE_OMIT_PATH

namespace cx {

// Builds an owning worker plan from the runner request and caller-supplied
// executable inputs. The executable, argument boundaries, and complete child
// environment remain explicit; this function never launches a process.
//
// native.api.process-count selects independent service processes. native.api.workers
// retains the per-server in-flight request limit. RunnerRequest carries the
// service host and port after cx-api has parsed native_app_arguments(native,
// tail). The manifest shutdown-timeout overrides the supplied default.
std::expected<api::WorkerPlan, api::WorkerPlanError>
native_api_worker_plan(const Json& native, const api::RunnerRequest& request,
                       const api::WorkerProgram& program,
                       std::chrono::milliseconds shutdown_budget = std::chrono::milliseconds{5000});

} // namespace cx
