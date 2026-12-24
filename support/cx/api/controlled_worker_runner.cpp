// SPDX-License-Identifier: Apache-2.0
#include <cx/api/controlled_worker_runner.hpp>
#include <cx/api/worker_process.hpp>

#include <charconv>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace cx::api {
namespace {
RunnerError control_error(std::string detail) {
    return {RunnerErrorCode::worker_control, std::move(detail)};
}
RunnerError control_error(const ipc::Error& error) {
    return control_error(error.operation + ": " + error.message);
}
}

std::expected<std::string, RunnerError>
run_controlled_worker(App& app, const RunnerRequest& request,
                      WorkerControlPeer& peer, std::stop_token stop,
                      RunnerCallbacks callbacks, OpenApiInfo info) {
    if (request.emit_openapi || request.emit_openapi_client)
        return std::unexpected(control_error("Worker control requires a listening runner"));
    std::stop_source stopping;
    std::stop_callback forward(stop, [&] { stopping.request_stop(); });
    std::optional<ipc::Error> watcher_error;
    auto startup = std::move(callbacks.startup);
    callbacks.startup = [&](const net::Endpoint& bound) {
        if (startup) startup(bound);
        auto ready = peer.mark_ready(bound);
        if (!ready)
            throw std::runtime_error(ready.error().operation + ": " + ready.error().message);
    };
    try {
        std::jthread watcher([&](std::stop_token done) {
            while (!done.stop_requested()) {
                auto result = peer.wait_for_stop(std::chrono::milliseconds(100), done);
                if (!result) {
                    if (!done.stop_requested()) {
                        watcher_error = std::move(result.error());
                        stopping.request_stop();
                    }
                    return;
                }
                if (*result) {
                    stopping.request_stop();
                    return;
                }
            }
        });
        auto result = run(app, request, stopping.get_token(), std::move(callbacks), std::move(info));
        watcher.request_stop();
        watcher.join();
        if (result && watcher_error) return std::unexpected(control_error(*watcher_error));
        return result;
    } catch (const std::exception& error) {
        return std::unexpected(control_error(std::string(error.what())));
    }
}

std::expected<std::string, RunnerError>
run_controlled_worker_from_environment(App& app, const RunnerRequest& request,
                      std::stop_token stop, RunnerCallbacks callbacks, OpenApiInfo info) {
    const char* prefix = std::getenv(worker_control_prefix_environment);
    const char* index_text = std::getenv(worker_index_environment);
    if (!prefix || !index_text)
        return std::unexpected(control_error("Worker control environment is incomplete"));
    const std::string_view index(index_text);
    std::size_t value{};
    const auto decoded = std::from_chars(index.data(), index.data() + index.size(), value);
    if (decoded.ec != std::errc{} || decoded.ptr != index.data() + index.size() ||
        value >= max_worker_control_workers)
        return std::unexpected(control_error("Worker index is invalid"));
    auto peer = WorkerControlPeer::open(prefix, value);
    if (!peer) return std::unexpected(control_error(peer.error()));
    return run_controlled_worker(app, request, *peer, stop, std::move(callbacks), std::move(info));
}
std::expected<std::string, RunnerError>
run_managed(App& app, const RunnerRequest& request, RunnerCallbacks callbacks, OpenApiInfo info) {
    if (std::getenv(worker_control_prefix_environment))
        return run_controlled_worker_from_environment(app, request, {}, std::move(callbacks), std::move(info));
    return run_interruptible(app, request, std::move(callbacks), std::move(info));
}
} // namespace cx::api
