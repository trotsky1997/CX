// SPDX-License-Identifier: Apache-2.0
#include "native_api_worker_inputs.hpp"
#include <cstdint>

namespace cx {

std::expected<api::WorkerPlan, api::WorkerPlanError>
native_api_worker_plan(const Json& native, const api::RunnerRequest& request,
                       const api::WorkerProgram& program,
                       std::chrono::milliseconds shutdown_budget) {
    const auto configuration = native_api_configuration(native);
    api::WorkerPlanOptions options;
    if(configuration.is_null())
        return std::unexpected(api::WorkerPlanError{api::WorkerPlanErrorCode::invalid_runner_options,
            "An explicit native API application is required"});
    options.process_count = configuration.value("processCount", std::size_t{1});
    if ((options.process_count > 1 || configuration.contains("proxyPort")) && request.options.endpoint.port() != 0)
        return std::unexpected(api::WorkerPlanError{api::WorkerPlanErrorCode::invalid_runner_options,
            "Multiple independent workers require an ephemeral port (port = 0)"});
    options.shutdown_budget = configuration.contains("shutdownTimeout")
        ? std::chrono::milliseconds{configuration.at("shutdownTimeout").get<std::int64_t>()} : shutdown_budget;
    options.bind_strategy = api::WorkerBindStrategy::per_worker;
    return api::make_worker_plan(request, program, options);
}

} // namespace cx
