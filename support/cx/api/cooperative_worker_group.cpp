// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cooperative_worker_group.hpp>
#include <cx/api/worker_ipc_control.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace cx::api {
namespace {

bool is_control_prefix_name(std::string_view name) {
    const std::string_view reserved = worker_control_prefix_environment;
    if (name.size() != reserved.size()) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        char c = name[i];
#ifdef _WIN32
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
#endif
        if (c != reserved[i]) return false;
    }
    return true;
}

} // namespace

std::expected<CooperativeWorkerGroupReport, WorkerProcessError>
run_cooperative_worker_group(const WorkerPlan& plan, std::string_view prefix,
                             std::chrono::milliseconds startup_timeout,
                             std::stop_token stop,
                             std::function<void(std::size_t)> on_ready,
                             std::function<void(std::size_t, const net::Endpoint&)> on_bound) {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono;
    if (startup_timeout < milliseconds::zero())
        return std::unexpected(WorkerProcessError{"Startup timeout must be nonnegative"});
    if (plan.workers().size() > max_worker_control_workers)
        return std::unexpected(WorkerProcessError{"Too many workers for control events"});
    for (const auto& worker : plan.workers())
        for (const auto& entry : worker.program.environment)
            if (is_control_prefix_name(entry.name))
                return std::unexpected(WorkerProcessError{"CX_API_WORKER_CONTROL_PREFIX is reserved"});

    auto commands = make_worker_commands(plan);
    if (!commands) return std::unexpected(commands.error());
    auto prefix_text = Text::from_utf8(prefix);
    auto name_text = Text::from_utf8(worker_control_prefix_environment);
    if (!prefix_text || !name_text)
        return std::unexpected(WorkerProcessError{"Invalid control prefix encoding"});
    for (auto& command : *commands) {
        // make_worker_commands always supplies a complete explicit environment.
        command.environment->push_back(app::ProcessEnvironmentEntry{*name_text, *prefix_text});
    }

    auto owner = WorkerControlOwner::create(prefix, commands->size());
    if (!owner)
        return std::unexpected(WorkerProcessError{"Could not create worker control events"});

    CooperativeWorkerGroupReport report;
    report.ready_indices.reserve(commands->size());
    report.ready_endpoints.reserve(commands->size());
    std::stop_source capture_stop;
    std::mutex mutex;
    std::condition_variable_any changed;
    bool finished = false;
    const auto started = Clock::now();

    // The capture thread owns the result until joined. All reads of finished
    // are protected by mutex, and report.captures is read only after joining.
    std::jthread capture_thread;
    try {
        capture_thread = std::jthread([&](std::stop_token owner_stop) {
            std::stop_callback cancel_capture(owner_stop, [&] { capture_stop.request_stop(); });
            try {
                report.captures = detail::run_worker_commands(*commands, capture_stop.get_token());
            } catch (const std::exception& e) {
                report.captures = std::unexpected(WorkerProcessError{e.what()});
            } catch (...) {
                report.captures = std::unexpected(WorkerProcessError{"Worker capture failed"});
            }
            {
                std::lock_guard lock(mutex);
                finished = true;
            }
            changed.notify_all();
        });
    } catch (const std::system_error& e) {
        return std::unexpected(WorkerProcessError{e.what()});
    }

    auto capture_finished = [&] {
        std::lock_guard lock(mutex);
        return finished;
    };
    // Compute remaining time from elapsed duration to avoid overflowing a
    // time_point when a caller supplies a very large timeout.
    for (const auto& worker : plan.workers()) {
        for (;;) {
            if (stop.stop_requested() || capture_finished()) break;
            const auto elapsed = duration_cast<milliseconds>(Clock::now() - started);
            if (elapsed >= startup_timeout) {
                report.startup_timed_out = true;
                break;
            }
            const auto slice = std::min(milliseconds{25}, startup_timeout - elapsed);
            auto ready = owner->wait_ready(worker.index, slice, stop);
            if (!ready) {
                if (!stop.stop_requested())
                    report.control_error = "Could not wait for worker readiness";
                break;
            }
            if (*ready) {
                report.ready_indices.push_back(worker.index);
                auto endpoint = owner->ready_endpoint(worker.index);
                if (!endpoint) {
                    report.control_error = endpoint.error().operation + ": " + endpoint.error().message;
                    break;
                }
                try {
                    if (*endpoint) {
                        report.ready_endpoints.push_back({worker.index, **endpoint});
                        if (on_bound) on_bound(worker.index, **endpoint);
                    }
                    if (on_ready) on_ready(worker.index);
                } catch (const std::exception& e) {
                    report.control_error = e.what();
                } catch (...) {
                    report.control_error = "Worker readiness callback failed";
                }
                break;
            }
        }
        if (stop.stop_requested() || report.startup_timed_out || report.control_error || capture_finished())
            break;
    }

    if (report.ready_indices.size() == commands->size() && !report.control_error) {
        std::unique_lock lock(mutex);
        changed.wait(lock, stop, [&] { return finished; });
    }

    // Signal even after an early capture completion. The event is manual reset
    // and a failed signal still leaves the forced cancellation path available.
    report.stop_requested = true;
    auto signalled = owner->request_stop();
    if (!signalled && !report.control_error)
        report.control_error = "Could not signal worker stop";

    {
        std::unique_lock lock(mutex);
        // Short waits also accommodate shutdown budgets larger than the
        // platform's condition-variable clock range.
        const auto shutdown_started = Clock::now();
        while (!finished) {
            const auto elapsed = duration_cast<milliseconds>(Clock::now() - shutdown_started);
            if (elapsed >= plan.shutdown_budget()) break;
            changed.wait_for(lock, std::min(milliseconds{100}, plan.shutdown_budget() - elapsed),
                             [&] { return finished; });
        }
        if (!finished) report.forced = true;
    }
    if (report.forced) capture_stop.request_stop();
    capture_thread.join();
    return report;
}

} // namespace cx::api
