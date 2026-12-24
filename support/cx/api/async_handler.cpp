// SPDX-License-Identifier: Apache-2.0
#include <cx/api/async_handler.hpp>
#include <algorithm>
#include <cx/api/errors.hpp>
#include <cx/http/problem.hpp>

#include <chrono>
#include <cstddef>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

cx::http::Response error_response(unsigned status, std::string_view title) {
    cx::http::Problem problem;
    problem.status = status;
    problem.title = title;
    auto response = cx::http::build_problem_response(problem);
    if (response) return std::move(*response);

    // Keep the status even if problem serialization fails.
    cx::http::Response fallback;
    fallback.status = status;
    fallback.reason = std::string(title);
    fallback.version = "HTTP/1.1";
    (void)fallback.headers.set("Content-Length", "0");
    return fallback;
}

cx::http::Response failure() {
    return internal_error_response();
}

cx::http::Response timeout() {
    return error_response(504, "Gateway Timeout");
}
cx::http::Response cancelled() {
    return error_response(503, "Service Unavailable");
}

// Declared after the task so stop is requested while its frame is alive,
// including when starting the task or executing a loop callback throws.
struct StopOnExit {
    std::stop_source& source;
    ~StopOnExit() { source.request_stop(); }
};

void drain_cancellation(cx::async::EventLoop& loop,
                        const cx::async::Task<cx::http::Response>& task,
                        std::size_t budget) {
    for (std::size_t i = 0; i < budget && !task.done(); ++i) {
        auto step = loop.poll_one();
        if (!step || !*step) break;
    }
}

cx::http::Response invoke_async(const RequestContext& context,
                                const AsyncHandler& handler,
                                const AsyncHandlerOptions& options) {
    try {
        bool deadline_fired = false;
        cx::async::EventLoop loop(options.loop_config);
        std::stop_source stop;
        std::stop_callback<std::function<void()>> external(context.cancellation(),[&]() noexcept {
            stop.request_stop();
            // A handler may have suspended without the token. Wake the loop
            // so the dispatching thread can release that task on cancellation.
            try { (void)loop.post([] {}); } catch(...) {}
        });
        if(stop.stop_requested()) return cancelled();
        const auto started = cx::async::EventLoop::clock::now();
        auto deadline = loop.schedule_after(options.timeout, [&deadline_fired] {
            deadline_fired = true;
        });
        if (!deadline) return failure();

        auto task = handler(context, loop, stop.get_token());
        StopOnExit stop_on_exit{stop};
        if (!task.valid()) return failure();
        task.start();

        std::size_t callbacks = 0;
        auto expired = [&] {
            return deadline_fired ||
                std::chrono::duration<long double>(cx::async::EventLoop::clock::now() - started) >=
                    std::chrono::duration<long double>(options.timeout);
        };
        while (!task.done() && callbacks < options.max_callbacks && !expired() && !stop.stop_requested()) {
            auto step = loop.run_one();
            if (!step || !*step) {
                if(stop.stop_requested()) break;
                return failure();
            }
            ++callbacks;
        }

        if(stop.stop_requested()) {
            drain_cancellation(loop,task,options.max_cancellation_callbacks);
            return cancelled();
        }
        if (expired() || (!task.done() && callbacks == options.max_callbacks)) {
            stop.request_stop();
            // Never wait for future timers during cancellation. Any remaining
            // suspended frame is destroyed here on the dispatching thread.
            drain_cancellation(loop, task, options.max_cancellation_callbacks);
            return timeout();
        }
        if (!task.done()) return failure();
        (void)loop.cancel(*deadline);
        return std::move(task).result();
    } catch (const HttpError& error) {
        return http_error_response(error);
    } catch (...) {
        return failure();
    }
}

} // namespace

std::expected<void, AppError> add_async(
    App& app, RouteSpec spec, AsyncHandler handler, AsyncHandlerOptions options) {
    if (!handler)
        return std::unexpected(AppError{AppErrorCode::empty_handler,
                                       "Async handler is empty", {}});
    if (options.timeout <= std::chrono::milliseconds::zero() ||
        options.max_callbacks == 0 || options.max_cancellation_callbacks == 0)
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                                       "Async timeout and callback budgets must be positive", {}});

    if(spec.responses.empty()) spec.responses.push_back({200,"Success",{}});
    for(const auto status : {500u,503u,504u})
        if(std::none_of(spec.responses.begin(),spec.responses.end(),[=](const auto& item){return item.status==status;}))
            spec.responses.push_back({status,status==504?"Gateway Timeout":status==503?"Service Unavailable":"Internal Server Error",
                BodySpec{"application/problem+json",http_problem_schema(),true}});
    return app.add(std::move(spec),
        [handler = std::move(handler), options](const RequestContext& context) {
            return invoke_async(context, handler, options);
        });
}

} // namespace cx::api
