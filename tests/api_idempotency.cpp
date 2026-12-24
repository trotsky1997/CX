// SPDX-License-Identifier: Apache-2.0
#include <cx/api/idempotency.hpp>
#include <cx/http/middleware.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

cx::http::Request make_request(std::string key = "key", std::string target = "/api/items") {
    cx::http::Request request;
    request.method = "POST";
    request.target = std::move(target);
    cx::http::detail::apply_header(request.headers, "Idempotency-Key", key, cx::http::HeaderMode::set);
    request.body = {std::byte{1}, std::byte{0}, std::byte{2}};
    return request;
}

cx::http::Response success() {
    cx::http::Response response;
    response.status = 201;
    response.reason = "Created";
    response.body = {std::byte{42}, std::byte{0}};
    cx::http::detail::apply_header(response.headers, "X-Result", "created", cx::http::HeaderMode::set);
    return response;
}

cx::api::IdempotencyOptions options() {
    cx::api::IdempotencyOptions result;
    result.prefixes = {"/api/"};
    return result;
}

void replay_and_conflicts() {
    auto middleware = cx::api::idempotency(options());
    int calls = 0;
    cx::http::Handler next = [&](const cx::http::Request&) { ++calls; return success(); };
    auto request = make_request();
    auto first = middleware(request, next);
    assert(first.status == 201 && calls == 1);
    first.body.clear();
    auto replay = middleware(request, next);
    assert(replay.status == 201 && replay.body == success().body && calls == 1);
    auto changed = request;
    changed.body.push_back(std::byte{3});
    assert(middleware(changed, next).status == 409 && calls == 1);
    changed = request;
    changed.target = "/api/items?x=1";
    assert(middleware(changed, next).status == 409 && calls == 1);
    changed = request;
    changed.method = "PUT";
    assert(middleware(changed, next).status == 409 && calls == 1);
    changed = request;
    cx::http::detail::apply_header(changed.headers, "Content-Type", "application/json", cx::http::HeaderMode::set);
    assert(middleware(changed, next).status == 409 && calls == 1);
    assert(middleware(make_request("other"), next).status == 201 && calls == 2);
}

void scope_and_limits() {
    auto config = options();
    config.max_entries = 1;
    config.max_key_bytes = 4;
    auto middleware = cx::api::idempotency(config);
    int calls = 0;
    cx::http::Handler next = [&](const cx::http::Request&) { ++calls; return success(); };
    assert(middleware(make_request("x", "/apix"), next).status == 201);
    auto get = make_request("x");
    get.method = "GET";
    assert(middleware(get, next).status == 201);
    auto no_key = cx::http::Request{};
    no_key.method = "POST";
    no_key.target = "/api";
    assert(middleware(no_key, next).status == 201);
    assert(middleware(make_request("12345"), next).status == 400);
    assert(middleware(make_request(""), next).status == 400);
    assert(middleware(make_request("x,y"), next).status == 400);
    assert(middleware(make_request("x", "/api?x=1"), next).status == 201);
    assert(middleware(make_request("y"), next).status == 503);
    assert(middleware(make_request("x", "/api?x=1"), next).status == 201);
    assert(calls == 4);
}

void pending_and_exception() {
    auto middleware = cx::api::idempotency(options());
    auto copy = middleware;
    auto request = make_request();
    std::promise<void> entered;
    std::promise<void> release;
    auto released = release.get_future().share();
    cx::http::Handler slow = [&](const cx::http::Request&) {
        entered.set_value();
        released.wait();
        return success();
    };
    auto running = std::async(std::launch::async, [&] { return middleware(request, slow); });
    entered.get_future().wait();
    cx::http::Handler next = [](const cx::http::Request&) { return success(); };
    assert(copy(request, next).status == 409);
    release.set_value();
    assert(running.get().status == 201);
    assert(copy(request, next).status == 201);

    auto other = make_request("throws");
    cx::http::Handler throwing = [](const cx::http::Request&) -> cx::http::Response {
        throw std::runtime_error("handler failed");
    };
    bool caught = false;
    try { static_cast<void>(middleware(other, throwing)); }
    catch (const std::runtime_error&) { caught = true; }
    assert(caught);
    assert(middleware(other, next).status == 201);
}

void expiration_and_unrepresentable() {
    auto config = options();
    config.max_entries = 1;
    config.ttl = std::chrono::steady_clock::duration{1};
    auto middleware = cx::api::idempotency(config);
    int calls = 0;
    cx::http::Handler next = [&](const cx::http::Request&) { ++calls; return success(); };
    assert(middleware(make_request("a"), next).status == 201);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(middleware(make_request("b"), next).status == 201 && calls == 2);

    config = options();
    config.max_response_bytes = 1;
    auto small = cx::api::idempotency(config);
    assert(small(make_request(), next).status == 201);
    assert(small(make_request(), next).status == 201 && calls == 4);

    config = options();
    config.max_request_bytes = 1;
    auto limited = cx::api::idempotency(config);
    assert(limited(make_request(), next).status == 503 && calls == 4);
}

void pipeline_and_options() {
    cx::http::Pipeline pipeline;
    auto added = pipeline.use(cx::api::idempotency(options()));
    assert(added.has_value());
    int calls = 0;
    auto handler = pipeline.handler([&](const cx::http::Request&) { ++calls; return success(); });
    assert(handler.has_value());
    assert((*handler)(make_request()).status == 201);
    assert((*handler)(make_request()).status == 201 && calls == 1);
    bool caught = false;
    try { static_cast<void>(cx::api::idempotency({})); }
    catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

} // namespace

int main() {
    replay_and_conflicts();
    scope_and_limits();
    pending_and_exception();
    expiration_and_unrepresentable();
    pipeline_and_options();
}
