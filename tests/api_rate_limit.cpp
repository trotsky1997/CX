// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/rate_limit.hpp>
#include <cx/api/test_client.hpp>

#include <cassert>
#include <chrono>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using namespace std::chrono_literals;
using Bucket = cx::async::TokenBucket;

std::string header_value(const cx::http::Response& response, const std::string& name) {
    for (const auto& header : response.headers) {
        if (header.name == name) return header.value;
    }
    return {};
}

void add_endpoint(cx::api::App& app, int& calls) {
    cx::api::RouteSpec route;
    route.path = "/limited";
    route.operation_id = "limited";
    auto added = app.add(std::move(route), [&calls](const cx::api::RequestContext&) {
        ++calls;
        cx::http::Response response{};
        response.status = 200;
        return response;
    });
    assert(added);
}

cx::http::Response send(const cx::api::TestClient& client) {
    auto result = client.send(cx::api::TestRequest("GET", "/limited"));
    assert(result);
    return std::move(result->response);
}

void global_limit() {
    cx::api::App app;
    int calls = 0;
    add_endpoint(app, calls);
    auto now = Bucket::time_point{};
    cx::api::RateLimitOptions options;
    options.capacity = 2;
    options.refill_interval = 1500ms;
    options.clock = [&] { return now; };
    auto installed = app.use(cx::api::rate_limit(options));
    assert(installed);
    cx::api::TestClient client(app);
    assert(send(client).status == 200);
    assert(send(client).status == 200);
    auto denied = send(client);
    assert(denied.status == 429);
    assert(header_value(denied, "Retry-After") == "2");
    assert(header_value(denied, "Content-Type").find("application/problem+json") != std::string::npos);
    assert(calls == 2);
    now += 600ms;
    denied = send(client);
    assert(denied.status == 429);
    assert(header_value(denied, "Retry-After") == "1");
    now += 900ms;
    assert(send(client).status == 200);
    assert(send(client).status == 429);
    now -= 1s;
    assert(send(client).status == 429);
    now += 2500ms;
    assert(send(client).status == 200);
    assert(calls == 4);
}

void keyed_limit() {
    cx::api::App app;
    int calls = 0;
    add_endpoint(app, calls);
    auto now = Bucket::time_point{};
    std::string key = "a";
    cx::api::RateLimitOptions options;
    options.capacity = 1;
    options.refill_interval = 3s;
    options.max_keys = 2;
    options.max_key_bytes = 3;
    options.key = [&](const cx::http::Request&) { return key; };
    options.clock = [&] { return now; };
    auto installed = app.use(cx::api::rate_limit(options));
    assert(installed);
    cx::api::TestClient client(app);
    assert(send(client).status == 200);
    assert(send(client).status == 429);
    key = "b";
    assert(send(client).status == 200);
    key = "c";
    auto denied = send(client);
    assert(denied.status == 429);
    assert(header_value(denied, "Retry-After").empty());
    key = "long";
    assert(send(client).status == 429);
    now += 3s;
    key = "a";
    assert(send(client).status == 200);
    key = "c";
    assert(send(client).status == 429);
    key = "b";
    assert(send(client).status == 200);
    assert(calls == 4);
}

void independent_state() {
    cx::api::App first;
    cx::api::App second;
    int first_calls = 0;
    int second_calls = 0;
    add_endpoint(first, first_calls);
    add_endpoint(second, second_calls);
    cx::api::RateLimitOptions options;
    options.clock = [] { return Bucket::time_point{}; };
    auto a = first.use(cx::api::rate_limit(options));
    auto b = second.use(cx::api::rate_limit(options));
    assert(a && b);
    cx::api::TestClient first_client(first);
    cx::api::TestClient second_client(second);
    assert(send(first_client).status == 200);
    assert(send(first_client).status == 429);
    assert(send(second_client).status == 200);
    assert(first_calls == 1 && second_calls == 1);
}

void invalid_options() {
    auto rejected = [](cx::api::RateLimitOptions options) {
        try {
            static_cast<void>(cx::api::rate_limit(std::move(options)));
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    cx::api::RateLimitOptions options;
    options.capacity = 0;
    assert(rejected(options));
    options = {};
    options.refill_interval = Bucket::duration::zero();
    assert(rejected(options));
    options = {};
    options.max_keys = 0;
    assert(rejected(options));
    options = {};
    options.max_key_bytes = 0;
    assert(rejected(options));
}

} // namespace

int main() {
    global_limit();
    keyed_limit();
    independent_state();
    invalid_options();
}
