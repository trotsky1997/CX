// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_response_length.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <vector>

using namespace cx::http;

int main() {
    {
        Response response;
        response.headers.add("Content-Length", "3");
        response.body = {std::byte{'a'}, std::byte{'b'}, std::byte{'c'}};
        auto accounting = Http2ResponseLength::create(response, "GET");
        assert(accounting);
        assert(accounting->accepted_payload_bytes() == 3);
        assert(accounting->finish());
    }
    {
        Response response;
        response.headers.add("content-length", "4");
        response.stream = ResponseStream::own([]() -> ChunkResult {
            return std::vector<std::byte>{std::byte{'a'}, std::byte{'b'}};
        });
        auto accounting = Http2ResponseLength::create(response, "GET");
        assert(accounting);
        assert(accounting->accept_payload(2));
        assert(!accounting->finish());
        assert(accounting->accept_payload(2));
        assert(accounting->finish());
    }
    {
        Response response;
        response.headers.add("Content-Length", "2");
        auto accounting = Http2ResponseLength::create(response, "HEAD");
        assert(accounting);
        assert(accounting->accept_payload(0));
        assert(!accounting->accept_payload(1));
        assert(accounting->finish());
    }
    {
        Response response;
        response.headers.add("Content-Length", "1");
        response.headers.add("content-length", "2");
        assert(!Http2ResponseLength::create(response, "GET"));
    }
    {
        Response response;
        response.headers.add("Content-Length", "1");
        response.body = {std::byte{'a'}, std::byte{'b'}};
        auto accounting = Http2ResponseLength::create(response, "GET");
        assert(!accounting);
    }
    {
        Response response;
        response.status = 204;
        response.headers.add("Content-Length", "0");
        auto accounting = Http2ResponseLength::create(response, "GET");
        assert(!accounting);
    }
    {
        Response response;
        response.status = 304;
        response.headers.add("Content-Length", "17");
        auto accounting = Http2ResponseLength::create(response, "GET");
        assert(accounting);
        assert(accounting->finish());
    }
}
