#include <cx/api/openapi_client.hpp>
// SPDX-License-Identifier: Apache-2.0
#include <cx/api/runner.hpp>

#include <cx/json.hpp>

#include <atomic>
#include <charconv>
#include <csignal>
#include <exception>
#include <mutex>
#include <thread>
#include <limits>
#include <string>
#include <string_view>

namespace cx::api {
namespace {

RunnerError argument_error(std::string detail) {
    return {RunnerErrorCode::invalid_argument, std::move(detail)};
}

bool parse_unsigned(std::string_view text, std::uint64_t& value) {
    if (text.empty()) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::atomic_flag interrupt_requested = ATOMIC_FLAG_INIT;
std::mutex interrupt_owner;

void record_interrupt(int) noexcept {
    interrupt_requested.test_and_set(std::memory_order_relaxed);
}

struct InterruptHandlers {
    using Handler = void (*)(int);
    Handler previous_int = SIG_ERR;
    Handler previous_term = SIG_ERR;

    bool install() {
        interrupt_requested.clear(std::memory_order_relaxed);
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

RunnerError callback_error(std::string detail) {
    return {RunnerErrorCode::callback, std::move(detail)};
}

std::string exception_detail(const std::exception_ptr& failure) {
    if(!failure) return "unknown exception";
    try { std::rethrow_exception(failure); }
    catch(const std::exception& error) { return error.what(); }
    catch(...) { return "unknown exception"; }
}

RunnerError lifespan_error(const LifespanError& failure) {
    std::string detail=failure.stage==LifespanStage::startup
        ? "application startup hook " : "application shutdown hook ";
    detail+=std::to_string(failure.hook_index)+": "+exception_detail(failure.failure);
    if(failure.rollback_failure)
        detail+="; cleanup also failed: "+exception_detail(failure.rollback_failure);
    return {RunnerErrorCode::lifespan,std::move(detail)};
}

} // namespace

std::expected<net::Endpoint, RunnerError>
runner_endpoint(std::string_view host, std::string_view port_text) {
    std::uint64_t port = 0;
    if (!parse_unsigned(port_text, port) || port > 65535)
        return std::unexpected(argument_error("--port must be an integer from 0 through 65535"));
    std::string address(host);
    if (address.find(':') != std::string::npos &&
        !(address.size() >= 2 && address.front() == '[' && address.back() == ']'))
        address = "[" + address + "]";
    address += ":" + std::to_string(port);
    auto text=cx::TextView::check(address);
    if(!text) return std::unexpected(RunnerError{RunnerErrorCode::endpoint,"invalid endpoint text"});
    auto parsed=net::Endpoint::parse(*text);
    if (!parsed)
        return std::unexpected(RunnerError{RunnerErrorCode::endpoint,
            "invalid numeric IP endpoint: " + address});
    return *parsed;
}

std::expected<RunnerRequest, RunnerError>
parse_runner_arguments(const std::vector<std::string_view>& arguments) {
    RunnerRequest request;
    std::string_view host = "127.0.0.1", port = "8080";
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto option = arguments[i];
        if (option == "--openapi") { request.emit_openapi = true; continue; }
        if (option == "--openapi-client") { request.emit_openapi_client = true; continue; }
        if (option != "--host" && option != "--port" && option != "--max-connections" &&
            option != "--workers" && option != "--io-timeout" && option != "--keep-alive-requests" &&
            option != "--max-request-bytes" && option != "--max-response-bytes" &&
            option != "--max-head-bytes" && option != "--max-header-fields" && option != "--listen-backlog" && option != "--protocol")
            return std::unexpected(argument_error("unknown option: " + std::string(option)));
        if (++i == arguments.size())
            return std::unexpected(argument_error("missing value for " + std::string(option)));
        const auto value = arguments[i];
        if (option == "--host") host = value;
        else if (option == "--port") port = value;
        else if(option=="--protocol") {
            if(value=="h2c")request.options.protocol=http::ServerProtocol::http2_prior_knowledge;
            else if(value=="http1")request.options.protocol=http::ServerProtocol::http1;
            else return std::unexpected(argument_error("protocol must be http1 or h2c"));
        }
        else {
            std::uint64_t number = 0;
            if (!parse_unsigned(value, number) || number == 0 || number > std::numeric_limits<std::size_t>::max())
                return std::unexpected(argument_error("invalid positive integer for " + std::string(option)));
            if (option == "--max-connections") request.options.max_connections = static_cast<std::size_t>(number);
            else if (option == "--workers") request.options.workers = static_cast<std::size_t>(number);
            else if (option == "--keep-alive-requests") request.options.max_requests_per_connection=static_cast<std::size_t>(number);
            else if (option == "--max-request-bytes") request.options.max_request_bytes=static_cast<std::size_t>(number);
            else if (option == "--max-response-bytes") request.options.max_response_bytes=static_cast<std::size_t>(number);
            else if (option == "--max-head-bytes") request.options.max_head_bytes=static_cast<std::size_t>(number);
            else if (option == "--max-header-fields") request.options.max_header_fields=static_cast<std::size_t>(number);
            else if (option == "--listen-backlog") {
                if(number>static_cast<std::uint64_t>((std::numeric_limits<int>::max)()))
                    return std::unexpected(argument_error("--listen-backlog is too large"));
                request.options.listen_backlog=static_cast<int>(number);
            } else {
                if (number > static_cast<std::uint64_t>(std::chrono::milliseconds::max().count()))
                    return std::unexpected(argument_error("--io-timeout is too large"));
                request.options.io_timeout = std::chrono::milliseconds(number);
            }
        }
    }
    auto endpoint = runner_endpoint(host, port);
    if (!endpoint) return std::unexpected(endpoint.error());
    request.options.endpoint = *endpoint;
    return request;
}

std::expected<std::string, RunnerError>
run(App& app, const RunnerRequest& request, std::stop_token stop,
    RunnerCallbacks callbacks, OpenApiInfo info) {
    if(request.emit_openapi_client) {
        auto generated=openapi_client_source(app);
        if(!generated)return std::unexpected(argument_error(generated.error().operation_id+" "+generated.error().detail));
        return std::move(generated->header);
    }
    if (request.emit_openapi)
        return cx::json::stringify(openapi_document(app, std::move(info)));
    if (request.options.max_connections == 0 || request.options.workers == 0 ||
        request.options.max_requests_per_connection == 0 || request.options.io_timeout.count() <= 0 ||
        request.options.max_request_bytes==0 || request.options.max_response_bytes==0 ||
        request.options.max_head_bytes==0 || request.options.max_header_fields==0 || request.options.listen_backlog<=0)
        return std::unexpected(argument_error("runner limits and I/O timeout must be positive"));

    auto listener = net::listen(request.options.endpoint,request.options.listen_backlog);
    if (!listener)
        return std::unexpected(RunnerError{RunnerErrorCode::listen,
            "failed to listen on requested endpoint", listener.error()});
    auto bound = listener->local_endpoint();
    if (!bound)
        return std::unexpected(RunnerError{RunnerErrorCode::listen,
            "listener created but bound endpoint could not be read", bound.error()});

    auto lifespan=app.lifespan().start();
    if(!lifespan) return std::unexpected(lifespan_error(lifespan.error()));
    auto finish=[&](std::optional<RunnerError> primary={})
        -> std::expected<std::string,RunnerError> {
        auto cleanup=lifespan->close();
        if(primary) {
            if(cleanup) primary->detail+="; "+lifespan_error(*cleanup).detail;
            return std::unexpected(std::move(*primary));
        }
        if(cleanup) return std::unexpected(lifespan_error(*cleanup));
        return std::string{};
    };

    try {
        if (callbacks.startup) callbacks.startup(*bound);
    } catch (const std::exception& error) {
        return finish(callback_error(error.what()));
    } catch (...) {
        return finish(callback_error("startup callback failed"));
    }
    ServerOptions options;
    options.max_accepted = request.options.max_connections;
    options.max_in_flight = request.options.workers;
    options.connection.read_timeout = request.options.io_timeout;
    options.connection.write_timeout = request.options.io_timeout;
    options.connection.max_requests_per_connection = request.options.max_requests_per_connection;
    options.connection.protocol=request.options.protocol;
    options.connection.body.max_decoded_bytes=request.options.max_request_bytes;
    options.connection.max_response_bytes=request.options.max_response_bytes;
    options.connection.head.max_head_bytes=request.options.max_head_bytes;
    options.connection.head.max_fields=request.options.max_header_fields;
    auto report = serve(*listener, app, stop, options);
    if (report && callbacks.shutdown) {
        try {
            callbacks.shutdown(*report);
        } catch (const std::exception& error) {
            return finish(callback_error(error.what()));
        } catch (...) {
            return finish(callback_error("shutdown callback failed"));
        }
    }
    if (!report)
        return finish(RunnerError{RunnerErrorCode::serve,
            "service failed while accepting or serving connections", {}, report.error()});
    return finish();
}

std::expected<std::string, RunnerError>
run_interruptible(App& app, const RunnerRequest& request, RunnerCallbacks callbacks, OpenApiInfo info) {
    if (request.emit_openapi) return run(app, request, {}, std::move(callbacks), std::move(info));
    std::unique_lock owner(interrupt_owner, std::try_to_lock);
    if (!owner.owns_lock())
        return std::unexpected(RunnerError{RunnerErrorCode::signal_handler,"an interruptible API runner is already active"});
    InterruptHandlers handlers;
    if (!handlers.install())
        return std::unexpected(RunnerError{RunnerErrorCode::signal_handler,"could not install service interrupt handlers"});
    std::stop_source service_stop;
    try {
        std::jthread watcher([&](std::stop_token done) {
            while (!done.stop_requested()) {
                if (interrupt_requested.test(std::memory_order_relaxed)) {
                    service_stop.request_stop();
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
            }
        });
        return run(app, request, service_stop.get_token(), std::move(callbacks), std::move(info));
    } catch (const std::exception& error) {
        return std::unexpected(RunnerError{RunnerErrorCode::serve,error.what()});
    } catch (...) {
        return std::unexpected(RunnerError{RunnerErrorCode::serve,"interruptible service failed"});
    }
}

} // namespace cx::api
