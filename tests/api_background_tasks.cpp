// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
using cx::http::CompletionStatus;
template<class T> void require(const T& value) { if (!value) throw std::runtime_error("background task expectation failed"); }
struct Resource {
    int& alive;
    explicit Resource(int& value) : alive(value) { ++alive; }
    ~Resource() { --alive; }
};
void resources(App& app, int& alive) {
    require(app.dependencies().scoped<Resource>([&](DependencyScope&) -> cx::Result<std::shared_ptr<Resource>, DependencyError> {
        return std::make_shared<Resource>(alive);
    }));
}
struct Capture {
    const RequestContext& context;
    int& released;
    Capture(const RequestContext& request, int& count) : context(request), released(count) {}
    ~Capture() { require(context.dependency<Resource>()); ++released; }
};
RouteSpec route(std::string path = "/value") {
    RouteSpec spec;
    spec.path = std::move(path);
    spec.operation_id = "background";
    return spec;
}
cx::http::Response accepted() {
    cx::http::Response response;
    response.status = 202;
    response.reason = "Accepted";
    response.body = {std::byte{'O'}, std::byte{'K'}};
    return response;
}

void bounded_registration_and_explicit_attachment() {
    BackgroundTasks tasks({2});
    require(tasks.add([value = std::make_unique<int>(1)] { require(*value == 1); }));
    require(tasks.add([] {}));
    auto overflow = tasks.add([] {});
    require(!overflow && overflow.error() == BackgroundTaskError::task_limit && tasks.report().registered == 2);
    BackgroundTasks empty({0});
    require(!empty.add([] {}));
    auto absent = BackgroundTasks().add(std::function<void()>{});
    require(!absent && absent.error() == BackgroundTaskError::empty_task);
    absent = BackgroundTasks().add(static_cast<void(*)()>(nullptr));
    require(!absent && absent.error() == BackgroundTaskError::empty_task);
    auto response = accepted();
    response.completion = cx::http::ResponseCompletion::own([] {});
    auto occupied = tasks.attach(response);
    require(!occupied && occupied.error() == BackgroundTaskError::response_has_completion);
    response.completion = {};
    require(tasks.attach(response));
    require(!tasks.add([] {}));
    auto repeated = tasks.attach(response);
    require(!repeated && repeated.error() == BackgroundTaskError::already_attached);
    require(response.completion.cancel() && tasks.report().status == CompletionStatus::cancelled && tasks.report().started == 0);
}

void complete_collection_runs_in_order_with_context() {
    App app;
    int alive = 0, captures_released = 0;
    resources(app, alive);
    std::vector<int> order;
    std::optional<BackgroundTasks> observed;
    require(app.add(route(), [&](const RequestContext& context) {
        require(context.dependency<Resource>() && alive == 1);
        BackgroundTasks tasks({3});
        require(tasks.add([capture = std::make_unique<Capture>(context, captures_released), &context, &order, &alive] {
            require(alive == 1 && context.request().target == "/value?mode=local");
            require(context.query_param("mode") == "local" && context.dependency<Resource>());
            order.push_back(1);
        }));
        require(tasks.add([&order] { order.push_back(2); throw std::runtime_error("private task failure"); }));
        require(tasks.add([&order] { order.push_back(3); }));
        auto response = accepted();
        require(tasks.attach(response));
        observed.emplace(std::move(tasks));
        require(order.empty());
        return response;
    }));
    const auto result = TestClient(app).send(TestRequest("GET", "/value").query("mode", "local"));
    require(result && result->response.status == 202 && result->response.body.size() == 2);
    require(order == std::vector<int>{1, 2, 3} && captures_released == 1 && alive == 0);
    const auto report = observed->report();
    require(report.registered == 3 && report.started == 3 && report.succeeded == 2 && report.failed == 1 && report.status == CompletionStatus::completed);
    auto completion_copy = result->response.completion;
    require(!completion_copy.complete() && order.size() == 3);
}

void stream_and_trailers_finish_before_tasks() {
    App app;
    int alive = 0, released = 0;
    resources(app, alive);
    std::vector<std::string> order;
    require(app.add(route(), [&](const RequestContext& context) {
        require(context.dependency<Resource>());
        cx::http::Response response;
        response.stream = cx::http::ResponseStream::own([&context, &order, sent = false]() mutable -> cx::http::ChunkResult {
            require(context.dependency<Resource>());
            if (std::exchange(sent, true)) { order.push_back("eof"); return std::optional<std::vector<std::byte>>{}; }
            order.push_back("chunk");
            return std::optional<std::vector<std::byte>>{std::vector<std::byte>{std::byte{'A'}}};
        });
        require(response.stream->trailers.set("X-Done", "yes"));
        BackgroundTasks tasks;
        require(tasks.add([capture = std::make_unique<Capture>(context, released), &order, &alive] {
            require(alive == 1 && order == std::vector<std::string>{"chunk", "eof"});
            order.push_back("task");
        }));
        require(tasks.attach(response));
        return response;
    }));
    const auto result = TestClient(app).send(TestRequest("GET", "/value"));
    require(result && result->trailers && result->trailers->first("X-Done") == "yes");
    require(result->response.body == std::vector<std::byte>{std::byte{'A'}} && order == std::vector<std::string>{"chunk", "eof", "task"});
    require(alive == 0 && released == 1);
}

void incomplete_collection_discards_every_capture() {
    // Buffered overflow, malformed stream, producer error/exception, stream
    // overflow and call-budget exhaustion all traverse TestClient's real exits.
    for (int mode = 0; mode != 6; ++mode) {
        App app;
        int alive = 0, released = 0, ran = 0;
        resources(app, alive);
        std::optional<BackgroundTasks> observed;
        cx::http::ResponseCompletion response_copy;
        require(app.add(route(), [&](const RequestContext& context) {
            require(context.dependency<Resource>());
            BackgroundTasks tasks;
            require(tasks.add([capture = std::make_unique<Capture>(context, released), &ran] { ++ran; }));
            auto response = accepted();
            if (mode != 0) {
                response.body.clear();
                response.stream.emplace();
                if (mode != 1) response.stream->producer = [mode]() -> cx::http::ChunkResult {
                    if (mode == 2) return std::unexpected(cx::http::ProducerError{"owned fixture failure", 1});
                    if (mode == 3) throw std::runtime_error("owned fixture exception");
                    return std::optional<std::vector<std::byte>>{std::vector<std::byte>{std::byte{'A'}, std::byte{'B'}}};
                };
            }
            require(tasks.attach(response));
            response_copy = response.completion;
            observed.emplace(std::move(tasks));
            return response;
        }));
        TestClientLimits limits;
        limits.max_body_bytes = mode == 5 ? 16 : 1;
        limits.max_producer_calls = 2;
        auto result = TestClient(app, limits).send(TestRequest("GET", "/value"));
        require(!result && ran == 0 && released == 1 && alive == 0);
        require(observed->report().status == CompletionStatus::cancelled && observed->report().started == 0);
        require(response_copy.status() == CompletionStatus::cancelled && !response_copy.complete());
    }
}

void dropped_response_and_handler_failure_release_context() {
    for (bool handler_throws : {false, true}) {
        App app;
        int alive = 0, released = 0, ran = 0;
        resources(app, alive);
        std::optional<BackgroundTasks> observed;
        require(app.add(route(), [&](const RequestContext& context) -> cx::http::Response {
            require(context.dependency<Resource>());
            BackgroundTasks tasks;
            require(tasks.add([capture = std::make_unique<Capture>(context, released), &ran] { ++ran; }));
            auto response = accepted();
            require(tasks.attach(response));
            observed.emplace(std::move(tasks));
            if (handler_throws) throw std::runtime_error("private handler failure");
            return response;
        }));
        {
            cx::http::Request request;
            request.target = "/value";
            auto response = app.dispatch(request);
            if (handler_throws) require(response.status == 500 && alive == 0 && released == 1);
            else require(response.status == 202 && alive == 1 && released == 0 && observed->report().status == CompletionStatus::pending);
            require(ran == 0);
        }
        require(alive == 0 && released == 1 && ran == 0 && observed->report().status == CompletionStatus::cancelled);
    }
}
} // namespace

int main() {
    bounded_registration_and_explicit_attachment();
    complete_collection_runs_in_order_with_context();
    stream_and_trailers_finish_before_tasks();
    incomplete_collection_discards_every_capture();
    dropped_response_and_handler_failure_release_context();
}
