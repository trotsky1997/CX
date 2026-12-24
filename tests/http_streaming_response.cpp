// SPDX-License-Identifier: Apache-2.0
#include <cx/http/exchange.hpp>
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
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace cx;
using namespace cx::http;
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
std::vector<std::byte> bytes_of(std::string_view text) {
    std::vector<std::byte> result;
    for (const unsigned char ch : text) result.push_back(static_cast<std::byte>(ch));
    return result;
}
std::string text_of(Bytes bytes) {
    std::string result;
    for (const auto byte : bytes) result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}
ChunkResult chunk(std::string_view text) { return std::optional<std::vector<std::byte>>(bytes_of(text)); }
ChunkResult end_of_stream() { return std::optional<std::vector<std::byte>>{}; }
void write_text(net::TcpStream& stream, std::string_view text) {
    auto remaining = std::as_bytes(std::span<const char>(text.data(), text.size()));
    while (!remaining.empty()) {
        const auto written = stream.write_some(remaining);
        require(written && *written != 0 && *written <= remaining.size());
        remaining = remaining.subspan(*written);
    }
}
struct Pair { net::Listener listener; net::TcpStream client, server; };
Pair loopback() {
    auto listener_result = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listener_result); auto listener = std::move(*listener_result);
    auto endpoint = listener.local_endpoint(); require(endpoint);
    auto client = net::connect(*endpoint); require(client);
    require(client->set_read_timeout(std::chrono::seconds(4)));
    require(client->set_write_timeout(std::chrono::seconds(4)));
    auto server = listener.accept(); require(server);
    return {std::move(listener), std::move(*client), std::move(*server)};
}
ServerOptions options_for(std::size_t count = 1) {
    ServerOptions options;
    options.max_requests_per_connection = count;
    options.read_timeout = std::chrono::seconds(4);
    options.write_timeout = std::chrono::seconds(4);
    return options;
}
struct Counts { std::atomic<unsigned> calls{0}, released{0}; };
struct Resource {
    Counts& counts;
    explicit Resource(Counts& state) : counts(state) {}
    ~Resource() { ++counts.released; }
};
class WireReader {
public:
    explicit WireReader(net::TcpStream& socket) : socket_(socket) {}
    ResponseHead head() {
        for (;;) {
            auto parsed = parse_response_head(available()); require(parsed);
            if (parsed->has_value()) {
                auto result = std::move(**parsed);
                require(result.consumed <= pending_.size()); consume(result.consumed);
                return result;
            }
            require(!eof_); more();
        }
    }
    BodyStep step(BodyDecoder& decoder) {
        if (pending_.empty() && !eof_) more();
        auto result = decoder.feed(available(), eof_);
        require(result && result->consumed <= pending_.size());
        const auto step = *result; consume(step.consumed);
        return step;
    }
    std::string finish(BodyDecoder& decoder) {
        for (;;) {
            if (step(decoder).complete) {
                const auto bytes = std::move(decoder).take_bytes();
                return text_of(Bytes(bytes.data(), bytes.size()));
            }
        }
    }
    std::string body(const ResponseHead& head, bool head_only = false) {
        BodyDecoder decoder(head_only ? BodyPlan{Framing::none, 0} : head.body);
        // Bodyless messages must not wait for another packet or an idle timeout.
        if (head_only || head.body.framing == Framing::none ||
            (head.body.framing == Framing::content_length && head.body.length == 0)) {
            const auto result = decoder.feed({}, false); require(result && result->complete);
            return {};
        }
        return finish(decoder);
    }
    void closed() { require(pending_.empty()); if (!eof_) more(); require(eof_ && pending_.empty()); }
    const std::string& wire() const { return wire_; }
private:
    Bytes available() const { return Bytes(pending_.data(), pending_.size()); }
    void consume(std::size_t count) { pending_.erase(pending_.begin(), pending_.begin() + count); }
    void more() {
        std::array<std::byte, 257> buffer{};
        const auto read = socket_.read_some(MutableBytes(buffer.data(), buffer.size()));
        require(read && read->count <= buffer.size() && (read->count != 0 || read->eof));
        pending_.insert(pending_.end(), buffer.begin(), buffer.begin() + read->count);
        wire_ += text_of(Bytes(buffer.data(), read->count)); eof_ = read->eof;
    }
    net::TcpStream& socket_;
    std::vector<std::byte> pending_;
    std::string wire_;
    bool eof_ = false;
};
std::string until_closed(net::TcpStream& stream) {
    std::string result;
    for (;;) {
        std::array<std::byte, 257> buffer{};
        const auto read = stream.read_some(MutableBytes(buffer.data(), buffer.size()));
        require(read && read->count <= buffer.size());
        result += text_of(Bytes(buffer.data(), read->count));
        if (read->eof) return result;
        require(read->count != 0);
    }
}
void incomplete_chunked(const std::string& wire) {
    const auto bytes = bytes_of(wire);
    auto parsed = parse_response_head(Bytes(bytes.data(), bytes.size()));
    require(parsed && parsed->has_value()); const auto& head = **parsed;
    require(head.body.framing == Framing::chunked && !head.headers.first("Content-Length"));
    BodyDecoder decoder(head.body);
    const auto body = Bytes(bytes.data(), bytes.size()).subspan(head.consumed);
    const auto result = decoder.feed(body, true);
    require(!result && result.error().code == BodyErrorCode::early_eof);
}

void incremental_chunk_and_keep_alive_tail() {
    auto pair = loopback(); auto options = options_for(2); Counts counts;
    std::promise<void> received_first;
    auto ready = received_first.get_future();
    std::vector<std::string> requests;
    Handler handler = [&](const Request& request) {
        requests.push_back(request.target);
        Response response;
        if (request.target == "/tail") { response.body = bytes_of("vector tail"); return response; }
        auto producer = [owned = std::make_unique<Resource>(counts), gate = std::move(ready), index = 0u]() mutable -> ChunkResult {
            ++owned->counts.calls;
            if (index++ == 0) return chunk("first");
            if (index == 2) {
                if (gate.wait_for(std::chrono::seconds(3)) != std::future_status::ready)
                    return std::unexpected(ProducerError{"first chunk was buffered instead of sent", 42});
                gate.get(); return chunk("second");
            }
            return end_of_stream();
        };
        response.stream = ResponseStream::own(std::move(producer));
        require(response.stream->trailers.set("X-End", "done"));
        return response;
    };
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.server), handler, options); });
    write_text(pair.client, "GET /stream HTTP/1.1\r\nHost: localhost\r\n\r\n");
    WireReader reader(pair.client); const auto first_head = reader.head();
    require(first_head.headers.first("Transfer-Encoding") == "chunked");
    require(!first_head.headers.first("Content-Length") && first_head.headers.first("Trailer") == "X-End");
    require(first_head.headers.first("Connection") == "keep-alive");
    BodyDecoder decoder(first_head.body); std::size_t produced = 0;
    while (produced < 5) {
        const auto step = reader.step(decoder); produced += step.produced;
        require(!step.complete);
    }
    require(produced == 5); received_first.set_value();
    require(reader.finish(decoder) == "firstsecond");
    write_text(pair.client, "GET /tail HTTP/1.1\r\nHost: localhost\r\n\r\n");
    const auto last = reader.head();
    require(last.headers.first("Content-Length") == "11" && !last.headers.first("Transfer-Encoding"));
    require(last.headers.first("Connection") == "close" && reader.body(last) == "vector tail");
    reader.closed(); worker.join();
    require(served && counts.calls == 3 && counts.released == 1);
    require(requests == std::vector<std::string>{"/stream", "/tail"});
    require(reader.wire().find("0\r\nX-End: done\r\n\r\n") != std::string::npos);
}

void suppressed_streams_do_not_call_producers() {
    auto pair = loopback(); auto options = options_for(4); Counts counts; unsigned handlers = 0;
    Handler handler = [&](const Request& request) {
        ++handlers; Response response;
        if (request.target == "/tail") {
            require(counts.released == 3); response.body = bytes_of("end"); return response;
        }
        response.stream = ResponseStream::own([owned = std::make_unique<Resource>(counts)]() -> ChunkResult {
            ++owned->counts.calls; return std::unexpected(ProducerError{"suppressed producer was called", 1});
        });
        if (request.target == "/no-content") { response.status = 204; response.reason = "No Content"; }
        if (request.target == "/not-modified") { response.status = 304; response.reason = "Not Modified"; }
        require(response.headers.set("Content-Length", "17"));
        return response;
    };
    write_text(pair.client,
        "HEAD /head HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /no-content HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /not-modified HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /tail HTTP/1.1\r\nHost: localhost\r\n\r\n");
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.server), handler, options); });
    WireReader reader(pair.client); const auto head = reader.head();
    require(head.headers.first("Content-Length") == "17" && !head.headers.first("Transfer-Encoding"));
    require(reader.body(head, true).empty());
    const auto no_content = reader.head();
    require(no_content.status == 204 && !no_content.headers.first("Content-Length") && !no_content.headers.first("Transfer-Encoding"));
    require(reader.body(no_content).empty());
    const auto unchanged = reader.head();
    require(unchanged.status == 304 && unchanged.headers.first("Content-Length") == "17");
    require(!unchanged.headers.first("Transfer-Encoding") && reader.body(unchanged).empty());
    const auto tail = reader.head(); require(reader.body(tail) == "end");
    reader.closed(); worker.join();
    require(served && counts.calls == 0 && counts.released == 3 && handlers == 4);
}

void producer_error_and_exception_close_incomplete_body() {
    for (bool throws : {false, true}) {
        auto pair = loopback(); auto options = options_for(2); Counts counts; unsigned handlers = 0;
        Handler handler = [&](const Request&) {
            ++handlers; Response response;
            response.stream = ResponseStream::own([owned = std::make_unique<Resource>(counts), throws]() -> ChunkResult {
                if (++owned->counts.calls == 1) return chunk("partial");
                if (throws) throw std::runtime_error("owned producer exception");
                return std::unexpected(ProducerError{"owned producer failure", 77});
            });
            return response;
        };
        write_text(pair.client, "GET /partial HTTP/1.1\r\nHost: localhost\r\n\r\n");
        Result<void, ExchangeError> served;
        std::thread worker([&] { served = serve_connection(std::move(pair.server), handler, options); });
        const auto wire = until_closed(pair.client); worker.join();
        require(!served && served.error().code == ExchangeErrorCode::handler);
        require(served.error().operation.find(throws ? "owned producer exception" : "producer code 77") != std::string::npos);
        require(counts.calls == 2 && counts.released == 1 && handlers == 1);
        incomplete_chunked(wire);
    }
}

void producer_and_wire_limits_are_finite() {
    for (unsigned mode = 0; mode != 5; ++mode) {
        auto pair = loopback(); auto options = options_for(2); Counts counts;
        if (mode == 4) options.max_response_bytes = 160;
        Handler handler = [&](const Request&) {
            Response response;
            response.stream = ResponseStream::own([owned = std::make_unique<Resource>(counts), mode]() -> ChunkResult {
                ++owned->counts.calls;
                if (mode == 0) return std::optional<std::vector<std::byte>>(std::vector<std::byte>{});
                return chunk(mode == 4 ? "0123456789abcdef0123456789abcdef" : "abc");
            });
            response.stream->max_producer_calls = mode == 0 ? 2 : 10;
            if (mode == 1) response.stream->chunk.max_chunk_bytes = 2;
            if (mode == 2) response.stream->chunk.max_chunks = 1;
            if (mode == 3) response.stream->chunk.max_payload_bytes = 4;
            return response;
        };
        write_text(pair.client, "GET /bounded HTTP/1.1\r\nHost: localhost\r\n\r\n");
        Result<void, ExchangeError> served;
        std::thread worker([&] { served = serve_connection(std::move(pair.server), handler, options); });
        const auto wire = until_closed(pair.client); worker.join();
        require(!served && served.error().code == ExchangeErrorCode::limit && counts.released == 1);
        require(counts.calls > 0 && counts.calls <= 10);
        if (mode == 0) require(counts.calls == 2); // The wrapper never invokes a third producer call.
        if (mode == 4) require(wire.size() <= options.max_response_bytes);
        incomplete_chunked(wire);
    }
}

void invalid_stream_framing_is_rejected_before_writing() {
    for (unsigned mode = 0; mode != 9; ++mode) {
        auto pair = loopback(); auto options = options_for(); Counts counts;
        Handler handler = [&](const Request&) {
            Response response;
            response.stream = ResponseStream::own([owned = std::make_unique<Resource>(counts)]() -> ChunkResult {
                ++owned->counts.calls; return end_of_stream();
            });
            if (mode == 0) response.body = bytes_of("ambiguous vector");
            if (mode == 1) require(response.headers.set("Content-Length", "0"));
            if (mode == 2) require(response.headers.set("Transfer-Encoding", "gzip"));
            if (mode == 3) {
                require(response.headers.append("Transfer-Encoding", "chunked"));
                require(response.headers.append("Transfer-Encoding", "chunked"));
            }
            if (mode == 5) require(response.stream->trailers.set("Content-Length", "0"));
            if (mode == 6) response.stream->max_producer_calls = 0;
            if (mode == 7) response.stream->chunk.max_encoded_bytes = 0;
            if (mode == 8) { response.status = 600; response.reason = "Unsupported Status"; }
            return response;
        };
        write_text(pair.client, mode == 4
            ? "GET /stream HTTP/1.0\r\nHost: localhost\r\n\r\n"
            : "GET /stream HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto served = serve_connection(std::move(pair.server), handler, options);
        require(!served && counts.calls == 0 && counts.released == 1);
        require(served.error().code == (mode == 6 || mode == 7 ? ExchangeErrorCode::limit : ExchangeErrorCode::handler));
        require(until_closed(pair.client).empty());
    }
}

void empty_finite_stream_finishes_and_releases() {
    auto pair = loopback(); auto options = options_for(); Counts counts;
    Handler handler = [&](const Request&) {
        Response response;
        response.stream = ResponseStream::own([owned = std::make_unique<Resource>(counts)]() -> ChunkResult {
            ++owned->counts.calls; return end_of_stream();
        });
        response.stream->max_producer_calls = 1;
        return response;
    };
    write_text(pair.client, "GET /empty HTTP/1.1\r\nHost: localhost\r\n\r\n");
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.server), handler, options); });
    WireReader reader(pair.client); const auto head = reader.head();
    require(head.headers.first("Transfer-Encoding") == "chunked" && reader.body(head).empty());
    reader.closed(); worker.join();
    require(served && counts.calls == 1 && counts.released == 1);
    require(reader.wire().ends_with("0\r\n\r\n"));
}
} // namespace

int main() {
    incremental_chunk_and_keep_alive_tail();
    suppressed_streams_do_not_call_producers();
    producer_error_and_exception_close_incomplete_body();
    producer_and_wire_limits_are_finite();
    invalid_stream_framing_is_rejected_before_writing();
    empty_finite_stream_finishes_and_releases();
}
