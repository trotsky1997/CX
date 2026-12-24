// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/runner.hpp>
#include <cx/api/worker_ipc_control.hpp>

namespace cx::api {


// Marks readiness only after the app's normal startup callback and lifespan
// have succeeded. The owner's named stop event enters the ordinary runner's
// cooperative shutdown path.
std::expected<std::string, RunnerError>
run_controlled_worker(App& app, const RunnerRequest& request,
                      WorkerControlPeer& peer, std::stop_token stop = {},
                      RunnerCallbacks callbacks = {},
                      OpenApiInfo info = {"cx-api", "1.0.0", {}});

std::expected<std::string, RunnerError>
run_controlled_worker_from_environment(App& app, const RunnerRequest& request,
                      std::stop_token stop = {}, RunnerCallbacks callbacks = {},
                      OpenApiInfo info = {"cx-api", "1.0.0", {}});

// Application entry supporting both a normal foreground server and a local
// supervisor that supplies the cooperative worker environment.
std::expected<std::string, RunnerError>
run_managed(App& app, const RunnerRequest& request, RunnerCallbacks callbacks = {},
            OpenApiInfo info = {"cx-api", "1.0.0", {}});

} // namespace cx::api
