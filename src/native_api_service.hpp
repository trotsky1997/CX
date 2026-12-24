// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_api.hpp"
#include "native_api_worker_inputs.hpp"
#include <functional>
#include <map>
#include <optional>

namespace cx {
struct NativeApiService {
    string operation;
    Json configuration;
    Strings arguments,tail;
    std::map<string,string> environment;
    api::RunnerRequest request;
    std::size_t process_count = 1;
    std::chrono::milliseconds startup_timeout{5000};
    std::chrono::milliseconds shutdown_timeout{5000};
    std::optional<net::Endpoint> proxy_endpoint;
};

// Owning configuration/argv preparation. Reads no files, starts no process and
// resolves no hostname. The actual cx-api parser selects the effective values.
NativeApiService native_api_service_plan(const Json& native,const Options&);
std::map<string,string> native_api_environment_configuration(const Json&);
Options native_api_service_run_options(const Json& native,const Options&);
Json native_api_service_report(const NativeApiService&);
std::map<string,string> native_api_service_environment(const NativeApiService&,
                                                       std::map<string,string> inherited);

// Preserves the normal native build/run dispatcher; this callback boundary is
// also available to unit source without starting a compiler or application.
using ApiServiceDispatch=std::function<int(const Options&)>;
int native_api_service_dispatch(const Json& native,const Options&,const ApiServiceDispatch&);
int api_service_command(const Options&);
int api_service_command(const Options&,const ApiServiceDispatch&);

// Called only after the normal native runner has selected an actual executable
// and constructed its established timeout/isolation command. Child environment
// entries are overlays and never modify the driver's process environment.
internal::ProcessResult native_api_service_process(const Path& application,const Path& program,
                                                   const Strings& arguments,const Path& cwd,
                                                   const Options&,
                                                   const std::map<string,string>& base_environment = {},
                                                   Json* worker_report = nullptr);

// Pure worker input construction using the existing WorkerPlan contract. This
// service path owns explicit independent processes; RunnerOptions::workers remains
// the actual in-flight request limit inside that server.
std::expected<api::WorkerPlan,api::WorkerPlanError>
native_api_service_worker(const Path& application,const NativeApiService&,
                          const std::map<string,string>& complete_environment, const Path& cwd = {});
}
