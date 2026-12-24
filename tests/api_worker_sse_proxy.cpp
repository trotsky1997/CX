// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_http_proxy.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace cx;
using namespace cx::api;
using namespace std::chrono_literals;

Bytes bytes(std::string_view text) {
    return std::as_bytes(std::span(text.data(), text.size()));
}

std::vector<std::byte> event(std::string_view text) {
    const auto payload = bytes(text);
    return {payload.begin(), payload.end()};
}

net::Endpoint ephemeral() {
    return net::Endpoint::from_ipv4({std::byte{127}, {}, {}, std::byte{1}}, 0);
}

void send(net::TcpStream& client, Bytes input) {
    while (!input.empty()) {
        const auto written = client.write_some(input);
        assert(written && *written > 0 && *written <= input.size());
        input = input.subspan(*written);
    }
}

void check_decoded_limit_across_drains() {
    http::BodyOptions options;
    options.max_decoded_bytes = 3;
    http::BodyDecoder decoder({http::Framing::chunked, 0}, options);
    const auto first = decoder.feed(bytes("2\r\nab\r\n"));
    assert(first && first->produced == 2 && decoder.take_available() == event("ab"));
    const auto second = decoder.feed(bytes("2\r\ncd\r\n"));
    assert(!second && second.error().code == http::BodyErrorCode::decoded_limit);
}
}

int main() {
    using namespace cx;
    using namespace cx::api;
    using namespace std::chrono_literals;

    check_decoded_limit_across_drains();
    auto upstream_listener = net::listen(ephemeral());
    auto front_listener = net::listen(ephemeral());
    assert(upstream_listener && front_listener);
    const auto upstream_address = upstream_listener->local_endpoint();
    const auto front_address = front_listener->local_endpoint();
    assert(upstream_address && front_address);

    std::mutex mutex;
    std::condition_variable changed;
    bool received_one = false;
    const http::Handler upstream = [&](const http::Request&) {
        http::Response response;
        assert(response.headers.set("Content-Type", "Text/Event-Stream; charset=utf-8"));
        response.stream = http::ResponseStream::own([&, stage = 0]() mutable -> http::ChunkResult {
            if (stage == 0) {
                ++stage;
                return std::optional{event("data: one\n\n")};
            }
            if (stage == 1) {
                std::unique_lock lock(mutex);
                if (!changed.wait_for(lock, 4s, [&] { return received_one; }))
                    return std::unexpected(http::ProducerError{"Front client did not receive the first event", 0});
                ++stage;
                return std::optional{event("data: two\n\n")};
            }
            return std::optional<std::vector<std::byte>>{};
        });
        return response;
    };

    http::ServerOptions upstream_options;
    upstream_options.read_timeout = upstream_options.write_timeout = 5s;
    std::jthread upstream_thread([&] {
        assert(http::serve_one(*upstream_listener, upstream, upstream_options));
    });
    WorkerEndpointPool pool;
    assert(pool.publish(0, *upstream_address));
    ServerOptions server;
    server.max_accepted = 1;
    server.max_in_flight = 1;
    server.connection.read_timeout = server.connection.write_timeout = 5s;
    std::jthread front_thread([&] {
        const auto report = serve_worker_http_proxy(*front_listener, pool, {}, server);
        assert(report && report->succeeded == 1);
    });

    auto client = net::connect(*front_address);
    assert(client && client->set_read_timeout(6s) && client->set_write_timeout(6s));
    send(*client, bytes("GET /events HTTP/1.1\r\nHost: localhost\r\nAccept: text/event-stream\r\n\r\n"));

    std::array<std::byte, 512> buffer{};
    std::vector<std::byte> pending;
    std::optional<http::ResponseHead> head;
    while (!head) {
        const auto read = client->read_some(buffer);
        assert(read && read->count > 0);
        pending.insert(pending.end(), buffer.begin(), buffer.begin() + read->count);
        auto parsed = http::parse_response_head(pending);
        assert(parsed);
        head = std::move(*parsed);
    }
    assert(head->status == 200 && head->body.framing == http::Framing::chunked);
    assert(head->headers.first("Content-Type") == "Text/Event-Stream; charset=utf-8");

    http::BodyDecoder decoder(head->body);
    std::string payload;
    auto consume = [&](Bytes input, bool eof) {
        const auto step = decoder.feed(input, eof);
        assert(step);
        const auto decoded = decoder.take_available();
        if (!decoded.empty())
            payload.append(reinterpret_cast<const char*>(decoded.data()), decoded.size());
        if (!received_one && payload.find("data: one\n\n") != std::string::npos) {
            {
                std::lock_guard lock(mutex);
                received_one = true;
            }
            changed.notify_one();
        }
        return step->complete;
    };

    bool complete = consume(Bytes(pending).subspan(head->consumed), false);
    while (!complete) {
        const auto read = client->read_some(buffer);
        assert(read && (read->count > 0 || read->eof));
        complete = consume(Bytes(buffer).first(read->count), read->eof);
    }
    assert(received_one && payload == "data: one\n\ndata: two\n\n");
    front_thread.join();
    upstream_thread.join();
}
