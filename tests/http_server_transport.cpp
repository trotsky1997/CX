// SPDX-License-Identifier: Apache-2.0
#include <cx/http/server_transport.hpp>
#include <cx/http/exchange.hpp>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>

namespace {

template<class T>
void require(const T& value) {
    if (!static_cast<bool>(value)) std::abort();
}

class MemoryStream {
public:
    std::string input = "GET /hello HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    std::string output;
    std::size_t position = 0;
    std::chrono::milliseconds read_timeout{0}, write_timeout{0};
    bool closed = false, write_shutdown = false;

    cx::Result<cx::io::Read, cx::net::NetError> read_some(cx::MutableBytes data) {
        if (closed) return std::unexpected(cx::net::NetError{"closed", "read_some"});
        const auto count = std::min(data.size(), input.size() - position);
        if (count != 0) std::memcpy(data.data(), input.data() + position, count);
        position += count;
        return cx::io::Read{count, position == input.size()};
    }
    cx::Result<std::size_t, cx::net::NetError> write_some(cx::Bytes data) {
        if (closed || write_shutdown)
            return std::unexpected(cx::net::NetError{"closed", "write_some"});
        const auto count = std::min<std::size_t>(data.size(), 7);
        if (count != 0) output.append(reinterpret_cast<const char*>(data.data()), count);
        return count;
    }
    cx::Result<void, cx::net::NetError> set_read_timeout(std::chrono::milliseconds timeout) {
        read_timeout = timeout;
        return {};
    }
    cx::Result<void, cx::net::NetError> set_write_timeout(std::chrono::milliseconds timeout) {
        write_timeout = timeout;
        return {};
    }
    cx::Result<void, cx::net::NetError> shutdown_write() {
        write_shutdown = true;
        return {};
    }
    cx::Result<void, cx::net::NetError> close() {
        closed = true;
        return {};
    }
};

static_assert(std::is_copy_constructible_v<cx::http::ServerTransport>);
static_assert(std::is_copy_assignable_v<cx::http::ServerTransport>);
static_assert(!std::is_convertible_v<MemoryStream&, cx::http::ServerTransport>);
static_assert(!std::is_constructible_v<cx::http::ServerTransport, MemoryStream&&>);

} // namespace

int main() {
    using namespace cx;
    MemoryStream stream;
    http::ServerTransport transport{stream};
    auto copy = transport;
    require(copy.set_read_timeout(std::chrono::milliseconds{11}));
    require(stream.read_timeout == std::chrono::milliseconds{11});

    http::ServerOptions options;
    options.read_timeout = std::chrono::milliseconds{125};
    options.write_timeout = std::chrono::milliseconds{250};
    bool handled = false;
    http::Handler handler = [&](const http::Request& request) {
        require(request.method == "GET");
        require(request.target == "/hello");
        handled = true;
        http::Response response;
        response.body = {std::byte{'h'}, std::byte{'i'}};
        return response;
    };
    auto served = http::serve_connection(transport, handler, options);
    require(served);
    require(handled);
    require(stream.closed);
    require(stream.read_timeout == options.read_timeout);
    require(stream.write_timeout == options.write_timeout);
    require(stream.output.starts_with("HTTP/1.1 200 "));
    const auto body_start = stream.output.find("\r\n\r\n");
    require(body_start != std::string::npos);
    require(stream.output.substr(body_start + 4) == "hi");

    MemoryStream shutdown_stream;
    http::ServerTransport shutdown_transport{shutdown_stream};
    require(shutdown_transport.shutdown_write());
    require(shutdown_stream.write_shutdown);
}
