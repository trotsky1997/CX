// SPDX-License-Identifier: Apache-2.0
#include <cx/api/sse.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/tcp.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
struct Counts { std::atomic<unsigned> calls{0}, released{0}; };
struct Resource {
    Counts& counts;
    explicit Resource(Counts& value) : counts(value) {}
    ~Resource() { ++counts.released; }
};
void write_text(cx::net::TcpStream& stream, std::string_view text) {
    auto bytes = std::as_bytes(std::span<const char>(text.data(), text.size()));
    while (!bytes.empty()) {
        const auto sent = stream.write_some(bytes); require(sent && *sent > 0 && *sent <= bytes.size());
        bytes = bytes.subspan(*sent);
    }
}
void read_more(cx::net::TcpStream& stream, std::string& wire, bool& eof) {
    std::array<std::byte, 257> buffer{};
    const auto read = stream.read_some(cx::MutableBytes(buffer.data(), buffer.size()));
    require(read && read->count <= buffer.size() && (read->count || read->eof));
    for (std::size_t i = 0; i < read->count; ++i)
        wire.push_back(static_cast<char>(std::to_integer<unsigned char>(buffer[i])));
    eof = read->eof;
}
} // namespace

int main() {
    using namespace cx::api;
    Counts counts; std::promise<void> received_first; auto gate = received_first.get_future();
    App app; RouteSpec spec; spec.path = "/events"; spec.operation_id = "events";
    spec.responses.push_back(sse_response_spec());
    require(app.add(std::move(spec), [&](const RequestContext& context) {
        SseOptions options; options.max_events = 2;
        auto response = sse_response([owned = std::make_unique<Resource>(counts), ready = std::move(gate),
            &context, step = 0u]() mutable -> SseEventResult {
            ++owned->counts.calls; require(context.request().target == "/events");
            if (step++ == 0) return std::optional<cx::http::Event>{{"step", "1", "first", 1000}};
            if (ready.wait_for(std::chrono::seconds(3)) != std::future_status::ready)
                return std::unexpected(cx::http::ProducerError{"First event was not delivered before requesting the second", 1});
            ready.get();
            return std::optional<cx::http::Event>{{"complete", "2", "done", {}}};
        }, options);
        require(response); return std::move(*response);
    }));
    auto listening = cx::net::listen(cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listening); auto listener = std::move(*listening);
    const auto endpoint = listener.local_endpoint(); require(endpoint);
    auto connected = cx::net::connect(*endpoint); require(connected); auto client = std::move(*connected);
    require(client.set_read_timeout(std::chrono::seconds(4)));
    require(client.set_write_timeout(std::chrono::seconds(4)));
    auto accepted = listener.accept(); require(accepted);
    cx::http::ServerOptions options;
    options.read_timeout = std::chrono::seconds(4); options.write_timeout = std::chrono::seconds(4);
    auto handler = app.handler(); cx::Result<void, cx::http::ExchangeError> served;
    std::thread server([&] { served = cx::http::serve_connection(std::move(*accepted), handler, options); });
    write_text(client, "GET /events HTTP/1.1\r\nHost: localhost\r\n\r\n");
    const std::string first_event = "event: step\nid: 1\nretry: 1000\ndata: first\n\n";
    std::string wire; bool eof = false;
    while (wire.find(first_event) == std::string::npos) { require(!eof); read_more(client, wire, eof); }
    received_first.set_value();
    while (!eof) read_more(client, wire, eof);
    server.join();
    require(served && counts.calls == 2 && counts.released == 1);
    const auto bytes = std::as_bytes(std::span<const char>(wire.data(), wire.size()));
    const auto parsed = cx::http::parse_response_head(bytes); require(parsed && parsed->has_value());
    const auto& head = **parsed;
    require(head.status == 200 && head.headers.first("Content-Type") == "text/event-stream");
    require(head.headers.first("Transfer-Encoding") == "chunked" && !head.headers.first("Content-Length"));
    require(head.headers.first("Connection") == "close" && wire.ends_with("0\r\n\r\n"));
    cx::http::BodyDecoder body(head.body);
    const auto done = body.feed(bytes.subspan(head.consumed), true); require(done && done->complete);
    const auto payload = std::move(body).take_bytes();
    cx::http::EventParser events;
    require(events.feed(cx::Bytes(payload.data(), payload.size())));
    require(events.finish());
    const auto received = events.take_events();
    require(received.size() == 2);
    require(received[0] == (cx::http::Event{"step", "1", "first", 1000}));
    require(received[1] == (cx::http::Event{"complete", "2", "done", {}}));
}
