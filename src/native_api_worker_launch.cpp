// SPDX-License-Identifier: Apache-2.0
#include "native_api_worker_launch.hpp"
#include "worker_deadline.hpp"
#include <cx/api/cooperative_worker_group.hpp>
#include <cx/api/worker_http_proxy.hpp>
#include <limits>
#include <stdexcept>
#include <array>
#include <atomic>
#include <csignal>
#include <mutex>
#include <thread>

namespace cx::api {
namespace {
std::atomic_flag interrupted = ATOMIC_FLAG_INIT;
std::mutex interrupt_owner;
void record_interrupt(int) noexcept { interrupted.test_and_set(std::memory_order_relaxed); }

struct InterruptHandlers {
    using Handler = void (*)(int);
    Handler previous_int = SIG_ERR;
    Handler previous_term = SIG_ERR;
    bool install() {
        interrupted.clear(std::memory_order_relaxed);
        previous_int = std::signal(SIGINT, record_interrupt);
        if (previous_int == SIG_ERR) return false;
        previous_term = std::signal(SIGTERM, record_interrupt);
        return previous_term != SIG_ERR;
    }
    ~InterruptHandlers() {
        if (previous_term != SIG_ERR) std::signal(SIGTERM, previous_term);
        if (previous_int != SIG_ERR) std::signal(SIGINT, previous_int);
    }
};

std::string endpoint_text(const net::Endpoint& endpoint) {
    std::array<char,128> buffer{};
    const auto value = endpoint.format_into(buffer);
    return std::string(buffer.data(), value.written);
}
void append_stream(std::string& target, const Buffer& buffer) {
    const auto bytes = buffer.bytes();
    if (!bytes.empty()) target.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}
}

std::expected<NativeWorkerLaunchResult, std::string> launch_native_worker_group(
    const WorkerPlan& plan, std::string_view prefix, std::chrono::milliseconds startup,
    std::chrono::milliseconds run_budget,
    std::function<void(std::size_t, std::string_view)> on_bound,
    std::optional<net::Endpoint> proxy_endpoint,
    std::function<void(std::string_view)> on_proxy_bound) {
    using namespace std::chrono;
    using Json = nlohmann::json;
    std::unique_lock owner(interrupt_owner);
    InterruptHandlers handlers;
    if (!handlers.install()) return std::unexpected("Could not install service interrupt handlers");
    std::stop_source stopping;
    std::optional<net::Listener> proxy_listener;
    std::optional<net::Endpoint> proxy_bound;
    WorkerEndpointPool pool;
    std::optional<Result<ServerReport,ServerError>> proxy_result;
    std::stop_source proxy_stop;
    std::stop_callback stop_proxy(stopping.get_token(), [&] { proxy_stop.request_stop(); });
    std::jthread proxy_thread;
    if (proxy_endpoint) {
        if (plan.workers().empty() || !is_local_worker_address(*proxy_endpoint))
            return std::unexpected("The worker proxy requires a local listener and at least one worker");
        const auto& runner = plan.workers().front().request.options;
        if (runner.protocol != http::ServerProtocol::http1)
            return std::unexpected("The local worker HTTP proxy requires HTTP/1 workers");
        auto listener = net::listen(*proxy_endpoint, runner.listen_backlog);
        if (!listener) return std::unexpected(listener.error().operation);
        auto bound = listener->local_endpoint();
        if (!bound) return std::unexpected(bound.error().operation);
        proxy_bound = *bound;
        proxy_listener.emplace(std::move(*listener));
    }
    services::SystemClock clock;
    const auto start = clock.monotonic_now();
    if (!start) return std::unexpected(start.error().message);
    // Only the monitor writes this value. The owner reads it after join.
    std::optional<services::ClockError> monitor_error;
    std::atomic<bool> deadline_reached = false;
    std::jthread monitor([&](std::stop_token done) {
        while (!done.stop_requested()) {
            if (interrupted.test(std::memory_order_relaxed)) {
                stopping.request_stop();
                return;
            }
            auto expired = worker_deadline_reached(clock, *start, run_budget);
            if (!expired) {
                monitor_error.emplace(std::move(expired.error()));
                stopping.request_stop();
                return;
            }
            if (*expired) {
                deadline_reached.store(true, std::memory_order_relaxed);
                stopping.request_stop();
                return;
            }
            std::this_thread::sleep_for(milliseconds{20});
        }
    });
    std::size_t ready = 0;
    const auto group = run_cooperative_worker_group(plan, prefix, startup, stopping.get_token(),
        [&](std::size_t) {
            if (!proxy_listener || ++ready != plan.workers().size()) return;
            if (pool.ready_endpoints().size() != plan.workers().size())
                throw std::runtime_error("Proxy requires every managed worker to publish a bound endpoint");
            auto server = plan.workers().front().server_options;
            const auto count = plan.workers().size();
            const auto cap = (std::numeric_limits<std::size_t>::max)();
            server.max_accepted = server.max_accepted > cap / count ? cap : server.max_accepted * count;
            http::ClientOptions upstream;
            const auto& limits = plan.workers().front().request.options;
            upstream.max_request_bytes = limits.max_request_bytes;
            upstream.body.max_decoded_bytes = limits.max_response_bytes;
            upstream.head = server.connection.head;
            proxy_thread = std::jthread([&, server, upstream](std::stop_token thread_stop) mutable {
                std::stop_callback interrupt(thread_stop, [&] { proxy_stop.request_stop(); });
                proxy_result.emplace(serve_worker_http_proxy(*proxy_listener, pool, proxy_stop.get_token(), server, upstream));
                if (!*proxy_result) stopping.request_stop();
            });
            if (on_proxy_bound) on_proxy_bound(endpoint_text(*proxy_bound));
        }, [&](std::size_t index, const net::Endpoint& endpoint) {
            if (proxy_listener && !pool.publish(index, endpoint))
                throw std::runtime_error("Proxy rejected a worker endpoint");
            if (on_bound) on_bound(index, endpoint_text(endpoint));
        });
    proxy_stop.request_stop();
    if (proxy_thread.joinable()) proxy_thread.join();
    monitor.request_stop();
    monitor.join();
    if (monitor_error) return std::unexpected(monitor_error->message);
    if (!group) return std::unexpected(group.error().detail);
    NativeWorkerLaunchResult result;
    result.report = {{"ready", group->ready_indices}, {"endpoints", Json::array()},
        {"stopRequested", group->stop_requested}, {"startupTimedOut", group->startup_timed_out},
        {"deadlineReached", deadline_reached.load(std::memory_order_relaxed)},
        {"forced", group->forced}, {"processes", Json::array()}};
    if (proxy_bound) {
        auto& proxy = result.report["proxy"];
        proxy = {{"endpoint", endpoint_text(*proxy_bound)}, {"started", proxy_result.has_value()}};
        if (proxy_result && *proxy_result) {
            const auto& served = **proxy_result;
            proxy.update({{"accepted",served.accepted},{"succeeded",served.succeeded},{"errors",served.errors},{"stopped",served.stopped}});
        } else if (proxy_result) {
            proxy["error"] = static_cast<int>(proxy_result->error().code);
            result.status = 1;
        }
    }
    for (const auto& bound : group->ready_endpoints)
        result.report["endpoints"].push_back({{"index", bound.index}, {"endpoint", endpoint_text(bound.endpoint)}});
    if (group->control_error) {
        result.err += *group->control_error + '\n';
        result.report["controlError"] = *group->control_error;
    }
    if (!group->captures) {
        result.err += group->captures.error().detail + '\n';
        result.status = 1;
    } else for (const auto& process : *group->captures) {
        Json child{{"index", process.index}};
        if (!process.capture || !*process.capture) {
            child["status"] = "capture-failed";
            result.status = 1;
        } else {
            const auto& captured = **process.capture;
            const int code = captured.status.exited() ? captured.status.value : 128 + captured.status.value;
            child.update({{"status", code}, {"cancelled", captured.cancelled},
                {"stdoutTruncated", captured.stdout_truncated}, {"stderrTruncated", captured.stderr_truncated}});
            append_stream(result.out, captured.stdout_bytes);
            append_stream(result.err, captured.stderr_bytes);
            if (result.status == 0 && code != 0) result.status = code;
        }
        result.report["processes"].push_back(std::move(child));
    }
    if (result.report.at("deadlineReached") == true) result.status = 124;
    else if (group->control_error || group->startup_timed_out || group->forced ||
             group->ready_indices.size() != plan.workers().size()) {
        if (result.status == 0) result.status = 1;
    }
    return result;
}
}
