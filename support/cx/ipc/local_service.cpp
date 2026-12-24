// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/local_service.hpp>

#include <algorithm>
#include <exception>
#include <future>
#include <memory>
#include <string>
#include <utility>

namespace cx::ipc {
namespace {
using namespace std::chrono_literals;

Error service_error(ErrorCode code, std::string message) {
    return {code, "serve_local", std::move(message)};
}

Result<void> run_handler(Connection connection, const ConnectionHandler& handler,
                         std::stop_token stop, ServiceClock::time_point deadline) {
    try {
        if (stop.stop_requested())
            return std::unexpected(service_error(ErrorCode::interrupted, "Service stopped"));
        if (ServiceClock::now() >= deadline)
            return std::unexpected(service_error(ErrorCode::timeout, "Service deadline reached"));
        return handler(connection, stop, deadline);
    } catch (const std::exception& e) {
        return std::unexpected(service_error(ErrorCode::system, e.what()));
    } catch (...) {
        return std::unexpected(service_error(ErrorCode::system, "Handler threw an exception"));
    }
}
} // namespace

Result<LocalServiceReport> serve_local(Listener listener, ::cx::async::Executor& executor,
                                     ConnectionHandler handler, LocalServiceOptions options,
                                     std::stop_token stop) {
    if (!listener.open())
        return std::unexpected(service_error(ErrorCode::closed, "Listener is closed"));
    if (!handler || !options.max_accepted || !options.max_in_flight)
        return std::unexpected(service_error(ErrorCode::limit, "Handler and positive limits required"));

    LocalServiceReport report;
    std::stop_source cancellation;
    std::stop_callback external_stop(stop, [&] { cancellation.request_stop(); });
    auto shared_handler = std::make_shared<ConnectionHandler>(std::move(handler));
    std::vector<std::future<Result<void>>> pending;
    pending.reserve(std::min(options.max_accepted, options.max_in_flight));

    auto collect = [&] {
        for (auto it = pending.begin(); it != pending.end();) {
            if (it->wait_for(0ms) != std::future_status::ready) {
                ++it;
                continue;
            }
            try {
                auto result = it->get();
                if (!result) report.errors.push_back(result.error());
            } catch (const std::exception& e) {
                report.errors.push_back(service_error(ErrorCode::system, e.what()));
            } catch (...) {
                report.errors.push_back(service_error(ErrorCode::system, "Executor task failed"));
            }
            ++report.completed;
            it = pending.erase(it);
        }
    };

    auto interrupted = [&] {
        if (stop.stop_requested()) {
            report.exit = ServiceExit::stopped;
            cancellation.request_stop();
            return true;
        }
        if (ServiceClock::now() >= options.deadline) {
            report.exit = ServiceExit::deadline;
            cancellation.request_stop();
            return true;
        }
        return false;
    };

    while (report.accepted < options.max_accepted) {
        collect();
        if (interrupted()) break;
        if (pending.size() >= options.max_in_flight) {
            pending.front().wait_for(10ms);
            continue;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            options.deadline - ServiceClock::now());
        if (remaining <= 0ms) continue;
        auto connection = listener.accept_for(std::min(remaining, 25ms), cancellation.get_token());
        if (!connection) {
            if (connection.error().code == ErrorCode::timeout ||
                connection.error().code == ErrorCode::would_block) continue;
            if (interrupted()) break;
            report.errors.push_back(connection.error());
            report.exit = ServiceExit::failure;
            cancellation.request_stop();
            break;
        }
        ++report.accepted;
        if (interrupted()) break;
        auto submitted = executor.try_submit(
            [connection = std::move(*connection), shared_handler, &cancellation,
             deadline = options.deadline](std::stop_token executor_stop) mutable {
                std::stop_callback stop_executor(executor_stop, [&] { cancellation.request_stop(); });
                return run_handler(std::move(connection), *shared_handler,
                                   cancellation.get_token(), deadline);
            });
        if (!submitted) {
            ++report.completed;
            report.errors.push_back(service_error(ErrorCode::limit,
                "Executor rejected connection handler (" +
                std::to_string(static_cast<int>(submitted.error())) + ")"));
            report.exit = ServiceExit::failure;
            cancellation.request_stop();
            break;
        }
        pending.push_back(std::move(*submitted));
    }

    listener.close();
    // Reaching the acceptance limit still allows accepted handlers to finish.
    while (!pending.empty()) {
        collect();
        if (pending.empty()) break;
        if (report.exit == ServiceExit::limit) (void)interrupted();
        pending.front().wait_for(10ms);
    }
    return report;
}

} // namespace cx::ipc
