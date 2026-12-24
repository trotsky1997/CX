// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/http/http2_frame.hpp>
#include <cx/http/hpack.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

template<class T> void require(const T& value,
                               std::source_location location = std::source_location::current()) {
    if (static_cast<bool>(value)) return;
    std::fprintf(stderr, "%s:%u: HTTP/2 loopback requirement failed\n",
                 location.file_name(), static_cast<unsigned>(location.line()));
    std::abort();
}

void write_all(cx::net::TcpStream& socket, cx::Bytes data) {
    while (!data.empty()) {
        auto step = socket.write_some(data);
        require(step && *step && *step <= data.size());
        data = data.subspan(*step);
    }
}

void send_frame(cx::net::TcpStream& socket, const cx::http::Http2Frame& frame) {
    auto wire = cx::http::encode_http2_frame(frame);
    require(wire);
    write_all(socket, *wire);
}

struct FrameReader {
    cx::net::TcpStream& socket;
    cx::http::Http2FrameDecoder decoder;

    cx::http::Http2Frame next() {
        while (!decoder.has_frame()) {
            std::array<std::byte, 1024> data{};
            auto got = socket.read_some(data);
            require(got && !got->eof && got->count > 0);
            require(decoder.feed(cx::Bytes(data.data(), got->count)));
        }
        auto frame = decoder.take_frame();
        require(frame);
        if (frame->type == 4 && !(frame->flags & 1)) {
            cx::http::Http2Frame ack;
            ack.type = 4;
            ack.flags = 1;
            send_frame(socket, ack);
        }
        return std::move(*frame);
    }
};

int main() {
    using namespace cx;
    using namespace std::chrono_literals;
    using Chunk = std::vector<std::byte>;
    constexpr std::string_view first = "data: one\n\n";
    constexpr std::string_view second = "data: two\n\n";
    std::atomic<unsigned> calls{0};
    api::App app;
    api::RouteSpec spec;
    spec.path = "/events";
    spec.operation_id = "events";
    require(app.add(std::move(spec), [&](const api::RequestContext& context) {
        require(context.request().version == "HTTP/2.0");
        http::Response response;
        require(response.headers.set("Content-Type", "text/event-stream"));
        response.stream.emplace();
        using Produced = decltype(response.stream->producer());
        response.stream->producer = [&]() -> Produced {
            const auto index = calls.fetch_add(1);
            require(index <= 2);
            if (index == 2) return std::optional<Chunk>{};
            const auto text = index == 0 ? first : second;
            const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
            return std::optional<Chunk>{Chunk(bytes.begin(), bytes.end())};
        };
        return response;
    }));

    auto server = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{}, std::byte{}, std::byte{1}}, 0));
    require(server);
    auto address = server->local_endpoint();
    require(address);
    auto client = net::connect(*address);
    require(client);
    auto accepted = server->accept();
    require(accepted);
    http::ServerOptions options;
    options.protocol = http::ServerProtocol::http2_prior_knowledge;
    options.max_requests_per_connection = 4;
    options.read_timeout = options.write_timeout = 3s;
    require(client->set_read_timeout(3s));
    require(client->set_write_timeout(3s));
    Result<void, http::ExchangeError> served;
    auto handler = app.handler();
    std::thread worker([&] {
        served = http::serve_connection(std::move(*accepted), handler, options);
    });
    {
        auto peer = std::move(*client);
        constexpr std::string_view preface = http::http2_client_preface;
        write_all(peer, std::as_bytes(std::span(preface.data(), preface.size())));
        http::Http2Frame settings;
        settings.type = 4;
        // SETTINGS_INITIAL_WINDOW_SIZE (0x4), value zero.
        settings.payload = {std::byte{}, std::byte{4}, std::byte{}, std::byte{}, std::byte{}, std::byte{}};
        send_frame(peer, settings);
        http::hpack::Encoder encoder;
        encoder.use_huffman();
        const std::array<http::hpack::Field, 4> fields{{
            {":method", "GET"}, {":path", "/events"},
            {":scheme", "http"}, {":authority", "localhost"}
        }};
        auto encoded = encoder.encode(fields);
        require(encoded);
        http::Http2Frame headers;
        headers.type = 1;
        headers.stream_id = 1;
        headers.flags = 5; // END_HEADERS | END_STREAM
        for (auto b : *encoded) headers.payload.push_back(static_cast<std::byte>(b));
        send_frame(peer, headers);

        FrameReader reader{peer, http::Http2FrameDecoder{}};
        http::hpack::Decoder response_headers;
        for (;;) {
            auto frame = reader.next();
            require(frame.type != 0 || frame.stream_id != 1);
            require(frame.type != 7 && !(frame.type == 3 && frame.stream_id == 1));
            if (frame.type == 1 && frame.stream_id == 1) {
                require((frame.flags & 4) && !(frame.flags & 1));
                http::hpack::Block block;
                for (auto b : frame.payload) block.push_back(std::to_integer<std::uint8_t>(b));
                auto decoded = response_headers.decode(block);
                require(decoded);
                bool status = false, content_type = false;
                for (const auto& field : *decoded) {
                    if (field.name == ":status" && field.value == "200") status = true;
                    if (field.name == "content-type" && field.value == "text/event-stream") content_type = true;
                }
                require(status && content_type);
                break;
            }
        }
        http::Http2Frame ping;
        ping.type = 6;
        ping.payload = {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
                        std::byte{5}, std::byte{6}, std::byte{7}, std::byte{8}};
        send_frame(peer, ping);
        for (;;) {
            auto frame = reader.next();
            require(frame.type != 0 || frame.stream_id != 1);
            require(frame.type != 7 && !(frame.type == 3 && frame.stream_id == 1));
            if (frame.type == 6 && (frame.flags & 1)) {
                require(frame.payload == ping.payload);
                break;
            }
        }
        require(calls.load() == 0);

        http::Http2Frame update;
        update.type = 8;
        update.stream_id = 1;
        update.payload = {std::byte{}, std::byte{}, std::byte{}, std::byte{64}};
        send_frame(peer, update);
        Chunk body;
        bool end_stream = false;
        while (!end_stream) {
            auto frame = reader.next();
            require(frame.type != 7 && !(frame.type == 3 && frame.stream_id == 1));
            if (frame.type == 0 && frame.stream_id == 1) {
                require(!(frame.flags & 8)); // No DATA padding expected.
                body.insert(body.end(), frame.payload.begin(), frame.payload.end());
                require(body.size() <= first.size() + second.size());
                end_stream = (frame.flags & 1) != 0;
            }
        }
        const auto expected_text = std::string(first) + std::string(second);
        const auto expected = std::as_bytes(std::span(expected_text.data(), expected_text.size()));
        require(body.size() == expected.size());
        require(std::equal(body.begin(), body.end(), expected.begin(), expected.end()));
        require(calls.load() == 3);
    } // Close the peer before joining the connection handler.
    worker.join();
    require(served);
}
