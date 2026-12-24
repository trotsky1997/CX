// SPDX-License-Identifier: Apache-2.0
#include <cx/http/middleware.hpp>
#include <cx/http/mount.hpp>
#include <cassert>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace cx::http;

Request make_request(std::string target) {
    Request request;
    request.method = "POST";
    request.target = std::move(target);
    request.version = "HTTP/1.0";
    request.body = {std::byte{0x41}, std::byte{0x00}, std::byte{0x42}};
    return request;
}

void test_mount_prefix_boundaries_and_forwarding() {
    std::size_t calls = 0;
    Request observed;
    auto mounted = mount("/api", [&](const Request& request) {
        ++calls;
        observed = request;
        Response response;
        response.status = 201;
        response.reason = "Created by mount";
        response.body = request.body;
        return response;
    });
    assert(mounted.has_value());

    Request input = make_request("/api/items/42?view=full");
    Response response = (*mounted)(input);
    assert(response.status == 201);
    assert(response.reason == "Created by mount");
    assert(calls == 1);
    assert(observed.method == input.method);
    assert(observed.target == "/items/42?view=full");
    assert(observed.version == input.version);
    assert(observed.body == input.body);
    assert(response.body == input.body);

    response = (*mounted)(make_request("/apix/items"));
    assert(response.status == 404);
    assert(response.reason == "Not Found");
    assert(response.version == "HTTP/1.0");
    assert(calls == 1);

    response = (*mounted)(make_request("/api"));
    assert(response.status == 201);
    assert(observed.target == "/");
    assert(calls == 2);

    response = (*mounted)(make_request("/api?mode=compact"));
    assert(response.status == 201);
    assert(observed.target == "/?mode=compact");
    assert(calls == 3);
}

void test_mount_table_longest_prefix_and_fallback() {
    MountTable table;
    std::vector<std::string> dispatched;
    assert(table.add("/", [&](const Request& request) {
        dispatched.push_back("root:" + request.target);
        Response response;
        response.status = 210;
        return response;
    }));
    assert(table.add("/api", [&](const Request& request) {
        dispatched.push_back("api:" + request.target);
        Response response;
        response.status = 211;
        return response;
    }));
    assert(table.add("/api/v2", [&](const Request& request) {
        dispatched.push_back("v2:" + request.target);
        Response response;
        response.status = 212;
        return response;
    }));

    Response response = table.dispatch(make_request("/api/v2/users?active=1"));
    assert(response.status == 212);
    assert(dispatched.back() == "v2:/users?active=1");

    response = table(make_request("/api/users"));
    assert(response.status == 211);
    assert(dispatched.back() == "api:/users");

    response = table.dispatch(make_request("/apix"));
    assert(response.status == 210);
    assert(dispatched.back() == "root:/apix");

    MountTable empty;
    response = empty.dispatch(make_request("/missing"));
    assert(response.status == 404);
    assert(response.reason == "Not Found");
}

void test_pipeline_composes_with_mount_and_owns_handlers() {
    auto lifetime = std::make_shared<int>(73);
    std::weak_ptr<int> lifetime_observer = lifetime;
    auto mounted = mount("/service", [owned = lifetime](const Request& request) {
        Response response;
        response.status = *owned;
        response.reason = request.target;
        return response;
    });
    assert(mounted.has_value());

    Pipeline pipeline;
    assert(pipeline.add([owned = lifetime](const Request& request, const Handler& next) {
        assert(*owned == 73);
        Response response = next(request);
        response.reason += "|outer";
        return response;
    }));
    auto composed_result = pipeline.handler(*mounted);
    assert(composed_result.has_value());
    Handler composed = std::move(*composed_result);

    pipeline.clear();
    mounted = std::unexpected(MountError{MountErrorCode::empty_handler, "released"});
    lifetime.reset();
    assert(!lifetime_observer.expired());

    Response response = composed(make_request("/service/health"));
    assert(response.status == 73);
    assert(response.reason == "/health|outer");
    response = composed(make_request("/other"));
    assert(response.status == 404);
    assert(response.reason == "Not Found|outer");

    composed = Handler{};
    assert(lifetime_observer.expired());
}

void test_middleware_failure_propagates_without_calling_next() {
    bool final_handler_called = false;
    Pipeline pipeline;
    assert(pipeline.add([](const Request&, const Handler&) -> Response {
        throw std::runtime_error("middleware failure");
    }));
    auto composed = pipeline.handler([&](const Request&) {
        final_handler_called = true;
        return Response{};
    });
    assert(composed.has_value());

    bool caught = false;
    try {
        static_cast<void>((*composed)(make_request("/")));
    } catch (const std::runtime_error& error) {
        caught = std::string(error.what()) == "middleware failure";
    }
    assert(caught);
    assert(!final_handler_called);
}

} // namespace

int main() {
    test_mount_prefix_boundaries_and_forwarding();
    test_mount_table_longest_prefix_and_fallback();
    test_pipeline_composes_with_mount_and_owns_handlers();
    test_middleware_failure_propagates_without_calling_next();
}
