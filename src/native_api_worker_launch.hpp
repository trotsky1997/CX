// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/worker_plan.hpp>
#include <cx/json_profile.hpp>
#include <chrono>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace cx::api {
struct NativeWorkerLaunchResult {
    int status = 0;
    std::string out;
    std::string err;
    nlohmann::json report;
};

// Owns a single local service group, with a cooperative interrupt/deadline.
std::expected<NativeWorkerLaunchResult, std::string> launch_native_worker_group(
    const WorkerPlan& plan, std::string_view prefix, std::chrono::milliseconds startup,
    std::chrono::milliseconds run_budget,
    std::function<void(std::size_t, std::string_view)> on_bound = {},
    std::optional<net::Endpoint> proxy_endpoint = {},
    std::function<void(std::string_view)> on_proxy_bound = {});
}
