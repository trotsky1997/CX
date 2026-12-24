// SPDX-License-Identifier: Apache-2.0

// Source-only loopback coverage for the API server. This test is intentionally
// not run here. It exercises two clients, a finite accept count, cancellation,
// and an idle client bounded by the connection I/O timeout.
#include <cx/api/server.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/tcp.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace {

std::vector<std::byte> bytes(const std::string& text) {
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (unsigned char ch : text) result.push_back(static_cast<std::byte>(ch));
    return result;
}

void finite_two_client_and_idle_drain() {
    using namespace std::chrono_literals;
    using namespace cx;

    auto bound = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    assert(bound);
    net::Listener listener = std::move(*bound);
    auto endpoint = listener.local_endpoint();
    assert(endpoint);

    std::atomic_size_t calls{0};
    http::Handler handler = [&](const http::Request&) {
        ++calls;
        http::Response response;
        response.body = bytes("ok");
        return response;
    };

    api::ServerOptions options;
    options.max_accepted = 2;
    options.max_in_flight = 2;
    options.connection.read_timeout = 150ms;
    options.connection.write_timeout = 150ms;

    api::ServerReport report;
    std::jthread server([&](std::stop_token token) {
        auto result = api::serve(listener, handler, token, options);
        assert(result);
        report = *result;
    });

    // One complete request and one connected idle peer. The idle peer is
    // closed after the configured read idle timeout; both sockets are local.
    auto first = net::connect(*endpoint);
    auto idle = net::connect(*endpoint);
    assert(first && idle);
    const std::string request = "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    auto payload = bytes(request);
    assert(first->write_some(payload));

    server.join();
    assert(report.accepted == 2);
    assert(report.succeeded + report.errors == 2);
    assert(calls.load() == 1);
}

void cooperative_stop_with_no_clients() {
    using namespace std::chrono_literals;
    using namespace cx;
    auto bound = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    assert(bound);
    net::Listener listener = std::move(*bound);
    http::Handler handler = [](const http::Request&) { return http::Response{}; };
    api::ServerOptions options;
    options.accept_poll_interval = 10ms;
    std::stop_source stop;
    api::ServerReport report;
    std::jthread server([&] {
        auto result = api::serve(listener, handler, stop.get_token(), options);
        assert(result);
        report = *result;
    });
    stop.request_stop();
    server.join();
    assert(report.stopped);
    assert(report.accepted == 0);
}

void active_request_receives_service_stop() {
    using namespace std::chrono_literals;
    using namespace cx;
    auto bound=net::listen(net::Endpoint::from_ipv4(
        {std::byte{127},std::byte{0},std::byte{0},std::byte{1}},0));
    assert(bound);
    net::Listener listener=std::move(*bound);
    auto endpoint=listener.local_endpoint();
    assert(endpoint);
    std::stop_source stop;
    std::atomic_bool seen{false};
    http::Handler handler=[&](const http::Request& request) {
        assert(request.cancellation.stop_possible());
        stop.request_stop();
        seen=request.cancellation.stop_requested();
        return http::Response{};
    };
    api::ServerOptions options;
    options.max_accepted=4;
    options.accept_poll_interval=10ms;
    options.connection.read_timeout=300ms;
    options.connection.write_timeout=300ms;
    options.connection.max_requests_per_connection=4;
    api::ServerReport report;
    std::jthread service([&] {
        auto result=api::serve(listener,handler,stop.get_token(),options);
        assert(result);
        report=*result;
    });
    auto peer=net::connect(*endpoint);
    assert(peer);
    const auto request=bytes("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
    assert(peer->write_some(request));
    service.join();
    assert(seen && report.stopped && report.accepted==1 && report.succeeded==1);
}

} // namespace

int main() {
    finite_two_client_and_idle_drain();
    cooperative_stop_with_no_clients();
    active_request_receives_service_stop();
}
