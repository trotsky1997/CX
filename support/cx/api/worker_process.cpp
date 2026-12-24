// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_process.hpp>

#include <array>
#include <cstddef>
#include <filesystem>
#include <new>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace cx::api {
namespace {

bool reserved_name(std::string_view name) {
    const std::string_view reserved = worker_index_environment;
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

// Produce a numeric host without brackets or DNS resolution.
std::string numeric_host(const net::Endpoint& endpoint) {
    const auto bytes = endpoint.address_bytes();
    if (endpoint.family() == net::AddressFamily::ipv4) {
        std::string host;
        for (std::size_t i = 0; i < 4; ++i) {
            if (i) host += '.';
            host += std::to_string(std::to_integer<unsigned>(bytes[i]));
        }
        return host;
    }
    constexpr char digits[] = "0123456789abcdef";
    std::string host;
    for (std::size_t i = 0; i < 16; i += 2) {
        if (i) host += ':';
        const unsigned value = (std::to_integer<unsigned>(bytes[i]) << 8) |
                               std::to_integer<unsigned>(bytes[i + 1]);
        for (int shift = 12; shift >= 0; shift -= 4)
            host += digits[(value >> shift) & 15u];
    }
    if (endpoint.scope_id()) host += '%' + std::to_string(endpoint.scope_id());
    return host;
}

bool absolute_path(const std::string& path) {
    // Interpret the UTF-8 program path using the platform filesystem rules.
    return std::filesystem::u8path(path).is_absolute();
}

} // namespace

std::expected<std::vector<app::ProcessCommand>, WorkerProcessError>
make_worker_commands(const WorkerPlan& plan) {
    using Commands = std::vector<app::ProcessCommand>;
    const auto& workers = plan.workers();
    if (plan.bind_strategy() != WorkerBindStrategy::per_worker || workers.empty())
        return std::unexpected(WorkerProcessError{"A nonempty per-worker plan is required"});

    Commands commands;
    commands.reserve(workers.size());
    for (const auto& worker : workers) {
        const auto& program = worker.program;
        const auto& options = worker.request.options;
        if (!absolute_path(program.executable))
            return std::unexpected(WorkerProcessError{"Worker executable must be an absolute path"});
        if (workers.size() > 1 && options.endpoint.port() != 0)
            return std::unexpected(WorkerProcessError{"Multiple independent workers require port zero"});
        for (const auto& entry : program.environment)
            if (reserved_name(entry.name))
                return std::unexpected(WorkerProcessError{"CX_API_WORKER_INDEX is reserved"});

        app::ProcessCommand command;
        auto executable = Text::from_utf8(std::string_view(program.executable));
        if (!executable)
            return std::unexpected(WorkerProcessError{"Executable is not valid UTF-8"});
        command.executable = std::move(*executable);
        if (!program.working_directory.empty()) {
            if (!absolute_path(program.working_directory))
                return std::unexpected(WorkerProcessError{"Worker directory must be an absolute path"});
            auto directory = Path::from_utf8(std::string_view(program.working_directory));
            if (!directory) return std::unexpected(WorkerProcessError{"Invalid worker working directory"});
            command.cwd = std::move(*directory);
        }
        auto append = [&](std::string_view value) -> bool {
            auto text = Text::from_utf8(value);
            if (!text) return false;
            command.argv.push_back(std::move(*text));
            return true;
        };
        for (const auto& arg : program.arguments)
            if (!append(arg))
                return std::unexpected(WorkerProcessError{"Argument is not valid UTF-8"});

        const char* protocol = nullptr;
        switch (options.protocol) {
        case http::ServerProtocol::http1: protocol = "http1"; break;
        case http::ServerProtocol::http2_prior_knowledge: protocol = "h2c"; break;
        default:
            return std::unexpected(WorkerProcessError{"Unsupported runner protocol"});
        }
        const std::array<std::pair<std::string, std::string>, 11> arguments{{
            {"--host", numeric_host(options.endpoint)},
            {"--port", std::to_string(options.endpoint.port())},
            {"--max-connections", std::to_string(options.max_connections)},
            {"--workers", std::to_string(options.workers)},
            {"--io-timeout", std::to_string(options.io_timeout.count())},
            {"--keep-alive-requests", std::to_string(options.max_requests_per_connection)},
            {"--max-request-bytes", std::to_string(options.max_request_bytes)},
            {"--max-response-bytes", std::to_string(options.max_response_bytes)},
            {"--max-head-bytes", std::to_string(options.max_head_bytes)},
            {"--max-header-fields", std::to_string(options.max_header_fields)},
            {"--listen-backlog", std::to_string(options.listen_backlog)}
        }};
        for (const auto& [name, value] : arguments) {
            if (!append(name) || !append(value))
                return std::unexpected(WorkerProcessError{"Invalid runner argument encoding"});
        }
        if (!append("--protocol") || !append(protocol))
            return std::unexpected(WorkerProcessError{"Invalid protocol encoding"});

        command.environment.emplace();
        auto& environment = *command.environment;
        environment.reserve(program.environment.size() + 1);
        auto add_environment = [&](std::string_view name, std::string_view value) {
            auto n = Text::from_utf8(name);
            auto v = Text::from_utf8(value);
            if (!n || !v) return false;
            environment.push_back(app::ProcessEnvironmentEntry{std::move(*n), std::move(*v)});
            return true;
        };
        for (const auto& entry : program.environment)
            if (!add_environment(entry.name, entry.value))
                return std::unexpected(WorkerProcessError{"Environment is not valid UTF-8"});
        if (!add_environment(worker_index_environment, std::to_string(worker.index)))
            return std::unexpected(WorkerProcessError{"Invalid worker index encoding"});
        commands.push_back(std::move(command));
    }
    return commands;
}

std::expected<std::vector<WorkerProcessResult>, WorkerProcessError>
run_worker_processes(const WorkerPlan& plan, std::stop_token stop) {
    auto commands = make_worker_commands(plan);
    if (!commands) return std::unexpected(commands.error());
    return detail::run_worker_commands(*commands, stop);
}

std::expected<std::vector<WorkerProcessResult>, WorkerProcessError>
detail::run_worker_commands(const std::vector<app::ProcessCommand>& commands, std::stop_token stop) {
    std::vector<WorkerProcessResult> results;
    results.reserve(commands.size());
    for (std::size_t index = 0; index < commands.size(); ++index)
        results.push_back({index, std::nullopt});

    std::stop_source group;
    std::stop_callback forward_stop(stop, [&] { group.request_stop(); });
    // Declare the threads after all objects they borrow so unwinding also joins
    // them while the commands, results, and stop source remain alive.
    std::vector<std::jthread> threads;
    threads.reserve(commands.size());
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (group.stop_requested()) break;
        try {
            threads.emplace_back([&, i] {
                try {
                    app::CaptureOptions options;
                    options.stop_token = group.get_token();
                    // CaptureOptions defaults bound each stream to 1 MiB.
                    results[i].capture.emplace(app::run_capture(commands[i], options));
                    if (!*results[i].capture) group.request_stop();
                } catch (const std::system_error& error) {
                    results[i].capture.emplace(std::unexpected(
                        app::CaptureError(app::CaptureStage::capture, error.code())));
                    group.request_stop();
                } catch (const std::bad_alloc&) {
                    results[i].capture.emplace(std::unexpected(app::CaptureError(
                        app::CaptureStage::capture, std::make_error_code(std::errc::not_enough_memory))));
                    group.request_stop();
                } catch (...) {
                    results[i].capture.emplace(std::unexpected(app::CaptureError(
                        app::CaptureStage::capture, std::make_error_code(std::errc::io_error))));
                    group.request_stop();
                }
            });
        } catch (const std::system_error& error) {
            results[i].capture.emplace(std::unexpected(
                app::CaptureError(app::CaptureStage::spawn, error.code())));
            group.request_stop();
            break;
        } catch (const std::bad_alloc&) {
            results[i].capture.emplace(std::unexpected(app::CaptureError(
                app::CaptureStage::spawn, std::make_error_code(std::errc::not_enough_memory))));
            group.request_stop();
            break;
        }
    }
    for (auto& thread : threads) thread.join();
    return results;
}

} // namespace cx::api
