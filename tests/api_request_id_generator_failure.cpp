// SPDX-License-Identifier: Apache-2.0
#include <cx/api/request_id.hpp>
#include <cassert>
#include <stdexcept>
#include <string>

int main() {
    using namespace cx::api;
    using namespace cx::http;
    int handler_calls = 0, generator_calls = 0;
    Handler handler = [&](const Request& request) {
        ++handler_calls;
        assert(request.headers.first("X-Request-Id"));
        Response response;
        assert(response.headers.set("X-Request-Id", "old"));
        return response;
    };
    RequestIdOptions options;
    options.accept_incoming = true;
    options.max_id_bytes = 8;
    options.generator = [&]() -> std::string {
        ++generator_calls;
        if (generator_calls == 1) throw std::runtime_error("internal-only");
        if (generator_calls == 2) return "too-long-value";
        return "valid";
    };
    auto middleware = request_id(options);
    assert(middleware);
    auto first = (*middleware)(Request{}, handler);
    assert(first.status == 500 && first.reason == "Internal Server Error");
    assert(first.body.empty() && !first.headers.first("X-Request-Id") && handler_calls == 0);
    auto second = (*middleware)(Request{}, handler);
    assert(second.status == 500 && handler_calls == 0);
    Request malformed;
    assert(malformed.headers.set("X-Request-Id", "bad id"));
    assert((*middleware)(malformed, handler).status == 400 && handler_calls == 0 && generator_calls == 2);
    Request incoming;
    assert(incoming.headers.set("X-Request-Id", "incoming"));
    auto reused = (*middleware)(incoming, handler);
    assert(reused.status == 200 && reused.headers.first("X-Request-Id") == "incoming");
    assert(handler_calls == 1 && generator_calls == 2);
    Request original;
    auto generated = (*middleware)(original, handler);
    assert(generated.status == 200 && generated.headers.first("X-Request-Id") == "valid");
    assert(!original.headers.first("X-Request-Id") && handler_calls == 2 && generator_calls == 3);
}
