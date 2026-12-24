// SPDX-License-Identifier: Apache-2.0
#include <cx/api/request_id.hpp>
#include <cx/api/test_client.hpp>

#include <atomic>
#include <cassert>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

void request_id_reaches_handler_and_response() {
    cx::api::App app;
    auto middleware = cx::api::request_id();
    assert(middleware);
    assert(app.use(std::move(*middleware)));

    std::string observed;
    auto added = app.add(cx::api::RouteSpec{"GET", "/id"},
        [&](const cx::api::RequestContext& context) {
            const auto value = context.header("X-Request-Id");
            assert(value);
            observed.assign(*value);
            return cx::http::Response{};
        });
    assert(added);

    cx::api::TestClient client(app);
    auto result = client.send(cx::api::TestRequest{"GET", "/id"});
    assert(result);
    const auto response_id = result->response.headers.first("X-Request-Id");
    assert(response_id);
    assert(*response_id == observed);
    assert(!observed.empty());
}

void accepted_ids_and_malformed_headers() {
    cx::api::App app;
    cx::api::RequestIdOptions options;
    options.accept_incoming = true;
    auto middleware = cx::api::request_id(std::move(options));
    assert(middleware);
    assert(app.use(std::move(*middleware)));
    assert(app.add(cx::api::RouteSpec{"GET", "/id"},
        [](const cx::api::RequestContext&) { return cx::http::Response{}; }));
    cx::api::TestClient client(app);

    auto accepted = client.send(cx::api::TestRequest{"GET", "/id"}.header("X-Request-Id", "caller_17"));
    assert(accepted);
    assert(accepted->response.headers.first("X-Request-Id") == "caller_17");

    auto malformed = client.send(cx::api::TestRequest{"GET", "/id"}.header("X-Request-Id", "bad\r\nid"));
    assert(malformed);
    assert(malformed->response.status == 400);

    auto duplicate = client.send(cx::api::TestRequest{"GET", "/id"}
        .header("X-Request-Id", "first").header("x-request-id", "second"));
    assert(duplicate);
    assert(duplicate->response.status == 400);
}

void limits_and_generator_validation() {
    assert(!cx::api::validate_request_id("", 8));
    assert(!cx::api::validate_request_id("123456789", 8));
    assert(!cx::api::validate_request_id("bad value", 32));
    assert(!cx::api::validate_request_id("non-ascii-\xC3\xA9", 32));

    cx::api::RequestIdOptions options;
    options.max_id_bytes = 4;
    options.generator = [] { return std::string("too-long"); };
    auto middleware = cx::api::request_id(std::move(options));
    assert(middleware);
}

void concurrent_generation_is_unique() {
    cx::api::App app;
    auto middleware = cx::api::request_id();
    assert(middleware);
    assert(app.use(std::move(*middleware)));
    std::mutex mutex;
    std::set<std::string> ids;
    assert(app.add(cx::api::RouteSpec{"GET", "/id"},
        [&](const cx::api::RequestContext& context) {
            auto id = context.header("X-Request-Id");
            assert(id);
            std::lock_guard lock(mutex);
            ids.emplace(*id);
            return cx::http::Response{};
        }));

    cx::api::TestClient client(app);
    std::vector<std::thread> workers;
    for (int i = 0; i < 32; ++i) {
        workers.emplace_back([&] {
            auto result = client.send(cx::api::TestRequest{"GET", "/id"});
            assert(result);
        });
    }
    for (auto& worker : workers) worker.join();
    assert(ids.size() == 32);
}

} // namespace

int main() {
    request_id_reaches_handler_and_response();
    accepted_ids_and_malformed_headers();
    limits_and_generator_validation();
    concurrent_generation_is_unique();
}
