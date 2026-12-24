// SPDX-License-Identifier: Apache-2.0
#include <cx/api/async_handler.hpp>
#include <cx/api/test_client.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace std::chrono_literals;
using cx::api::App;
using cx::api::RequestContext;
using cx::api::RouteSpec;
using cx::async::EventLoop;
using cx::async::Task;
using cx::http::Response;

Response text(std::string_view value) {
    Response response;
    response.status = 200;
    response.reason = "OK";
    for (char ch : value) response.body.push_back(static_cast<std::byte>(ch));
    return response;
}

std::string body_text(const Response& response) {
    std::string value;
    for (auto ch : response.body) value.push_back(static_cast<char>(std::to_integer<unsigned char>(ch)));
    return value;
}

RouteSpec route(std::string path, std::string operation) {
    RouteSpec spec;
    spec.path = std::move(path);
    spec.operation_id = std::move(operation);
    return spec;
}

Task<Response> immediate(const RequestContext& context, EventLoop&, std::stop_token) {
    co_return text(context.request().target);
}

Task<Response> timer_handler(const RequestContext&, EventLoop& loop, std::stop_token token) {
    auto result = co_await loop.sleep_for(1ms, token);
    if (!result) throw std::runtime_error("timer failed");
    co_return text("timer complete");
}

struct FrameGuard {
    int& destroyed;
    ~FrameGuard() { ++destroyed; }
};

Task<Response> slow_handler(const RequestContext&, EventLoop& loop, std::stop_token token,
                            int& cancelled, int& destroyed) {
    FrameGuard guard{destroyed};
    auto result = co_await loop.sleep_for(1h, token);
    if (!result && result.error() == cx::async::LoopError::cancelled) ++cancelled;
    co_return text("late");
}

Task<Response> failing_handler(const RequestContext&, EventLoop& loop,
                               std::stop_token token, int& destroyed) {
    FrameGuard guard{destroyed};
    auto result = co_await loop.sleep_for(1ms, token);
    if (!result) throw std::runtime_error("sleep failed");
    throw std::runtime_error("private handler failure");
    co_return text("unreachable");
}

Task<Response> posting_handler(const RequestContext&, EventLoop& loop,
                               std::stop_token, int& destroyed) {
    FrameGuard guard{destroyed};
    auto posted = loop.post([] { throw std::runtime_error("private callback failure"); });
    if (!posted) throw std::runtime_error("post failed");
    auto result = co_await loop.sleep_for(1h);
    (void)result;
    co_return text("unreachable");
}

Task<Response> queued_handler(const RequestContext&, EventLoop& loop,
                              std::stop_token token, int& destroyed) {
    FrameGuard guard{destroyed};
    auto posted = loop.post([] {});
    if (!posted) throw std::runtime_error("post failed");
    auto result = co_await loop.sleep_for(1h, token);
    (void)result;
    co_return text("late");
}

Response dispatch(const App& app, std::string target) {
    cx::http::Request request;
    request.target = std::move(target);
    return app.dispatch(request);
}

void test_success() {
    App app;
    assert(cx::api::add_async(app, route("/immediate", "immediate"), immediate));
    assert(cx::api::add_async(app, route("/timer", "timer"), timer_handler));
    auto response = dispatch(app, "/immediate");
    assert(response.status == 200 && body_text(response) == "/immediate");
    response = dispatch(app, "/timer");
    assert(response.status == 200 && body_text(response) == "timer complete");
    assert(app.routes().size() == 2);
}

void test_timeout() {
    App app;
    int cancelled = 0;
    int destroyed = 0;
    cx::api::AsyncHandlerOptions options;
    options.timeout = 5ms;
    auto handler = [&](const RequestContext& ctx, EventLoop& loop, std::stop_token token) {
        return slow_handler(ctx, loop, token, cancelled, destroyed);
    };
    assert(cx::api::add_async(app, route("/slow", "slow"), handler, options));
    auto response = dispatch(app, "/slow");
    assert(response.status == 504);
    assert(response.headers.first("Content-Type") == "application/problem+json");
    assert(cancelled == 1 && destroyed == 1);
}

void test_callback_budget() {
    App app;
    int destroyed = 0;
    cx::api::AsyncHandlerOptions options;
    options.max_callbacks = 1;
    assert(cx::api::add_async(app, route("/budget", "budget"),
        [&](const RequestContext& ctx, EventLoop& loop, std::stop_token token) {
            return queued_handler(ctx, loop, token, destroyed);
        }, options));
    assert(dispatch(app, "/budget").status == 504);
    assert(destroyed == 1);
}

void test_failures() {
    App app;
    int destroyed = 0;
    assert(cx::api::add_async(app, route("/failure", "failure"),
        [&](const RequestContext& ctx, EventLoop& loop, std::stop_token token) {
            return failing_handler(ctx, loop, token, destroyed);
        }));
    assert(cx::api::add_async(app, route("/callback", "callback"),
        [&](const RequestContext& ctx, EventLoop& loop, std::stop_token token) {
            return posting_handler(ctx, loop, token, destroyed);
        }));
    auto response = dispatch(app, "/failure");
    assert(response.status == 500);
    assert(body_text(response).find("private handler failure") == std::string::npos);
    assert(destroyed == 1);
    response = dispatch(app, "/callback");
    assert(response.status == 500);
    assert(body_text(response).find("private callback failure") == std::string::npos);
    assert(destroyed == 2);
}

void test_registration() {
    App app;
    cx::api::AsyncHandlerOptions options;
    options.timeout = 0ms;
    auto result = cx::api::add_async(app, route("/invalid", "invalid"), immediate, options);
    assert(!result && result.error().code == cx::api::AppErrorCode::invalid_metadata);
    options.timeout = 1s;
    options.max_callbacks = 0;
    result = cx::api::add_async(app, route("/invalid", "invalid"), immediate, options);
    assert(!result);
    result = cx::api::add_async(app, route("/empty", "empty"), cx::api::AsyncHandler{});
    assert(!result && result.error().code == cx::api::AppErrorCode::empty_handler);
    assert(app.routes().empty());
    auto move_only = [value = std::make_unique<int>(42)](
        const RequestContext&, EventLoop&, std::stop_token) -> Task<Response> {
        co_return text(std::to_string(*value));
    };
    assert(cx::api::add_async(app, route("/owned", "owned"), std::move(move_only)));
    assert(body_text(dispatch(app, "/owned")) == "42");
}

Task<Response> externally_cancelled(const RequestContext&,EventLoop& loop,std::stop_token token,
                                     std::stop_source& source,bool use_token,int& cancelled,int& destroyed) {
    FrameGuard guard{destroyed};
    if(!loop.post([&source] { source.request_stop(); }))
        throw std::runtime_error("post failed");
    auto result=co_await loop.sleep_for(1h,use_token?token:std::stop_token{});
    if(!result && result.error()==cx::async::LoopError::cancelled) ++cancelled;
    co_return text("late");
}

void test_request_cancellation() {
    App app;
    int invoked=0;
    assert(cx::api::add_async(app,route("/before","before"),
        [&](const RequestContext& context,EventLoop& loop,std::stop_token token) {
            ++invoked;
            return immediate(context,loop,token);
        }));
    std::stop_source stopped;
    stopped.request_stop();
    cx::api::TestClient client(app);
    cx::api::TestRequest before("GET","/before");
    before.cancel_with(stopped.get_token());
    const auto early=client.send(before);
    assert(early && early->response.status==503 && invoked==0);

    for(bool use_token:{false,true}) {
        App active;
        std::stop_source source;
        int cancelled=0,destroyed=0;
        assert(cx::api::add_async(active,route("/active","active"),
            [&](const RequestContext& context,EventLoop& loop,std::stop_token token) {
                return externally_cancelled(context,loop,token,source,use_token,cancelled,destroyed);
            }));
        cx::api::TestRequest request("GET","/active");
        request.cancel_with(source.get_token());
        const auto result=cx::api::TestClient(active).send(request);
        assert(result && result->response.status==503 && destroyed==1);
        assert(cancelled==(use_token?1:0));
    }
}

} // namespace

int main() {
    test_success();
    test_timeout();
    test_callback_budget();
    test_failures();
    test_registration();
    test_request_cancellation();
}
