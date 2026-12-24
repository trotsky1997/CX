// SPDX-License-Identifier: Apache-2.0
#include <cx/http/exchange.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/tcp.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace cx;
using namespace cx::http;
template<class T> void require(const T& value) {
    if (!static_cast<bool>(value)) std::abort();
}
std::vector<std::byte> bytes_of(std::string_view text) {
    std::vector<std::byte> bytes;
    for (const unsigned char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}
std::string string_of(Bytes bytes) {
    std::string text;
    for (const auto byte : bytes) text.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return text;
}
void write_text(net::TcpStream& stream, std::string_view text) {
    auto bytes = std::as_bytes(std::span<const char>(text.data(), text.size()));
    while (!bytes.empty()) {
        const auto written = stream.write_some(bytes);
        require(written && *written != 0 && *written <= bytes.size());
        bytes = bytes.subspan(*written);
    }
}
struct LoopbackPair {
    net::Listener listener;
    net::TcpStream client;
    net::TcpStream accepted;
};
LoopbackPair loopback() {
    auto listener_result = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listener_result);
    auto listener = std::move(*listener_result);
    auto endpoint = listener.local_endpoint(); require(endpoint);
    auto client = net::connect(*endpoint); require(client);
    require(client->set_read_timeout(std::chrono::seconds(3)));
    require(client->set_write_timeout(std::chrono::seconds(3)));
    auto accepted = listener.accept(); require(accepted);
    return {std::move(listener), std::move(*client), std::move(*accepted)};
}
ServerOptions persistent(std::size_t maximum) {
    ServerOptions options;
    options.max_requests_per_connection = maximum;
    options.read_timeout = std::chrono::seconds(3);
    options.write_timeout = std::chrono::seconds(3);
    return options;
}
struct ObservedResponse { ResponseHead head; std::string body; };
class ResponseReader {
public:
    explicit ResponseReader(net::TcpStream& stream) : stream_(stream) {}
    ObservedResponse read(bool head_only = false) {
        ResponseHead head;
        for (;;) {
            auto parsed = parse_response_head(Bytes(buffer_.data(), buffer_.size()));
            require(parsed);
            if (parsed->has_value()) {
                head = std::move(**parsed);
                require(head.consumed <= buffer_.size());
                consume(head.consumed);
                break;
            }
            require(!eof_);
            more();
        }
        BodyDecoder decoder(head_only ? BodyPlan{Framing::none, 0} : head.body);
        for (;;) {
            auto step = decoder.feed(Bytes(buffer_.data(), buffer_.size()), eof_);
            require(step && step->consumed <= buffer_.size());
            consume(step->consumed);
            if (step->complete) {
                const auto bytes = std::move(decoder).take_bytes();
                return {std::move(head), string_of(Bytes(bytes.data(), bytes.size()))};
            }
            require(buffer_.empty() && !eof_);
            more();
        }
    }
    void closed() {
        require(buffer_.empty());
        if (!eof_) more();
        require(eof_ && buffer_.empty());
    }
private:
    void consume(std::size_t count) { buffer_.erase(buffer_.begin(), buffer_.begin() + count); }
    void more() {
        std::array<std::byte, 257> part{};
        auto read = stream_.read_some(MutableBytes(part.data(), part.size()));
        require(read && read->count <= part.size() && (read->count != 0 || read->eof));
        buffer_.insert(buffer_.end(), part.begin(), part.begin() + read->count);
        eof_ = read->eof;
    }
    net::TcpStream& stream_;
    std::vector<std::byte> buffer_;
    bool eof_ = false;
};
Response echo(const Request& request) {
    Response result;
    result.body = bytes_of(request.target + ":" + string_of(Bytes(request.body.data(), request.body.size())));
    return result;
}

void sequential_requests_and_cap() {
    auto pair = loopback();
    auto options = persistent(2);
    std::vector<std::string> seen;
    Handler handler = [&](const Request& request) { seen.push_back(request.target); return echo(request); };
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
    ResponseReader reader(pair.client);
    write_text(pair.client, "POST /first HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nfirst");
    const auto first = reader.read();
    require(first.body == "/first:first" && first.head.headers.first("Connection") == "keep-alive");
    // This request is written only after the complete first response was read.
    write_text(pair.client, "GET /second HTTP/1.1\r\nHost: localhost\r\n\r\n");
    const auto second = reader.read();
    require(second.body == "/second:" && second.head.headers.first("Connection") == "close");
    reader.closed();
    worker.join();
    require(served && seen == std::vector<std::string>{"/first", "/second"});
}

void buffered_none_fixed_chunked_and_following_request() {
    auto pair = loopback();
    auto options = persistent(4);
    std::vector<std::string> seen;
    Handler handler = [&](const Request& request) { seen.push_back(request.target); return echo(request); };
    // All requests are already queued before the server starts. Reads can split
    // them at any boundary; the request decoder must retain all unconsumed bytes.
    write_text(pair.client,
        "GET /empty HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "POST /fixed HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\n\r\nabc"
        "POST /chunked HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"
        "1\r\nd\r\n2\r\nef\r\n0\r\nX-Local: end\r\n\r\n"
        "GET /tail HTTP/1.1\r\nHost: localhost\r\n\r\n");
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
    ResponseReader reader(pair.client);
    for (const auto& expected : std::vector<std::string>{"/empty:", "/fixed:abc", "/chunked:def", "/tail:"}) {
        const auto response = reader.read(); require(response.body == expected);
        require(response.head.headers.first("Connection") == (expected == "/tail:" ? "close" : "keep-alive"));
    }
    reader.closed(); worker.join();
    require(served && seen == std::vector<std::string>{"/empty", "/fixed", "/chunked", "/tail"});
}

void default_and_connection_close_rules() {
    for (unsigned mode = 0; mode != 4; ++mode) {
        auto pair = loopback(); auto options = persistent(5);
        if (mode == 0) options.max_requests_per_connection = ServerOptions{}.max_requests_per_connection;
        unsigned calls = 0;
        Handler handler = [&](const Request&) {
            ++calls; Response response; response.body = bytes_of("closed");
            if (mode == 3) require(response.headers.append("Connection", "x-local, cLoSe"));
            return response;
        };
        const std::string wire = mode == 1
            ? "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n"
            : mode == 2
            ? "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\ncOnNeCtIoN: x-local, ClOsE\r\n\r\n"
            : "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n";
        Result<void, ExchangeError> served;
        std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
        write_text(pair.client, wire);
        ResponseReader reader(pair.client); const auto response = reader.read();
        require(response.body == "closed" && response.head.headers.first("Connection") == "close");
        reader.closed(); worker.join(); require(served && calls == 1);
    }
}

void http10_explicit_keep_alive() {
    auto pair = loopback(); auto options = persistent(3); unsigned calls = 0;
    Handler handler = [&](const Request& request) {
        ++calls; auto response = echo(request); response.version = request.version; return response;
    };
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
    ResponseReader reader(pair.client);
    write_text(pair.client, "GET /one HTTP/1.0\r\nHost: localhost\r\nConnection: KeEp-AlIvE\r\n\r\n");
    const auto first = reader.read();
    require(first.head.version == "HTTP/1.0" && first.head.headers.first("Connection") == "keep-alive");
    write_text(pair.client, "GET /two HTTP/1.0\r\nHost: localhost\r\nConnection: keep-alive, close\r\n\r\n");
    const auto last = reader.read(); require(last.head.headers.first("Connection") == "close");
    reader.closed(); worker.join(); require(served && calls == 2);
}

void head_and_bodyless_response_boundaries() {
    auto pair = loopback(); auto options = persistent(4); unsigned calls = 0;
    Handler handler = [&](const Request& request) {
        ++calls; Response response;
        if (request.target == "/no-content") { response.status = 204; response.reason = "No Content"; }
        else if (request.target == "/not-modified") { response.status = 304; response.reason = "Not Modified"; }
        response.body = bytes_of(request.target == "/done" ? "done" : "hidden");
        return response;
    };
    write_text(pair.client,
        "HEAD /head HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /no-content HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /not-modified HTTP/1.1\r\nHost: localhost\r\n\r\n"
        "GET /done HTTP/1.1\r\nHost: localhost\r\n\r\n");
    Result<void, ExchangeError> served;
    std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
    ResponseReader reader(pair.client);
    const auto head = reader.read(true); require(head.body.empty() && head.head.headers.first("Content-Length") == "6");
    const auto no_content = reader.read(); require(no_content.head.status == 204 && no_content.body.empty());
    const auto unchanged = reader.read(); require(unchanged.head.status == 304 && unchanged.body.empty());
    const auto last = reader.read(); require(last.body == "done" && last.head.headers.first("Connection") == "close");
    reader.closed(); worker.join(); require(served && calls == 4);
}

void eof_between_requests_and_idle_timeout() {
    for (bool timeout : {false, true}) {
        auto pair = loopback(); auto options = persistent(3); unsigned calls = 0;
        if (timeout) options.read_timeout = std::chrono::milliseconds(40);
        Handler handler = [&](const Request& request) { ++calls; return echo(request); };
        Result<void, ExchangeError> served;
        write_text(pair.client, "GET /idle HTTP/1.1\r\nHost: localhost\r\n\r\n");
        std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
        ResponseReader reader(pair.client); const auto first = reader.read();
        require(first.body == "/idle:" && first.head.headers.first("Connection") == "keep-alive");
        if (!timeout) require(pair.client.shutdown_write());
        worker.join();
        if (timeout) require(!served && served.error().code == ExchangeErrorCode::read);
        else require(served);
        reader.closed(); require(calls == 1);
    }
}

void partial_next_message_is_early_eof() {
    for (const auto& tail : std::vector<std::string>{
            "GET /partial HTTP/1.1\r\nHost:",
            "POST /partial HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nab",
            "POST /partial HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nab"}) {
        auto pair = loopback(); auto options = persistent(3); unsigned calls = 0;
        Handler handler = [&](const Request& request) { ++calls; return echo(request); };
        write_text(pair.client, "GET /complete HTTP/1.1\r\nHost: localhost\r\n\r\n" + tail);
        require(pair.client.shutdown_write());
        Result<void, ExchangeError> served;
        std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
        ResponseReader reader(pair.client); require(reader.read().body == "/complete:");
        reader.closed(); worker.join();
        require(!served && served.error().code == ExchangeErrorCode::early_eof && calls == 1);
    }
}

void invalid_next_head_and_handler_error_close() {
    for (bool handler_error : {false, true}) {
        auto pair = loopback(); auto options = persistent(3); unsigned calls = 0;
        Handler handler = [&](const Request& request) {
            ++calls; auto response = echo(request);
            if (request.target == "/bad") require(response.headers.set("Content-Length", "999"));
            return response;
        };
        Result<void, ExchangeError> served;
        std::thread worker([&] { served = serve_connection(std::move(pair.accepted), handler, options); });
        write_text(pair.client, "GET /first HTTP/1.1\r\nHost: localhost\r\n\r\n");
        ResponseReader reader(pair.client); require(reader.read().body == "/first:");
        write_text(pair.client, handler_error
            ? "GET /bad HTTP/1.1\r\nHost: localhost\r\n\r\n"
            : "GET /bad HTTP/1.1\r\nHost: localhost\r\nConnection: close;invalid\r\n\r\n");
        reader.closed(); worker.join();
        require(!served && served.error().code == (handler_error ? ExchangeErrorCode::handler : ExchangeErrorCode::invalid_request));
        require(calls == (handler_error ? 2u : 1u));
    }
}

void invalid_request_count_and_empty_eof() {
    for (bool invalid_count : {false, true}) {
        auto pair = loopback(); auto options = persistent(invalid_count ? 0 : 2); unsigned calls = 0;
        Handler handler = [&](const Request&) { ++calls; return Response{}; };
        if (!invalid_count) require(pair.client.shutdown_write());
        const auto served = serve_connection(std::move(pair.accepted), handler, options);
        require(!served && calls == 0);
        require(served.error().code == (invalid_count ? ExchangeErrorCode::limit : ExchangeErrorCode::early_eof));
    }
}

void unsupported_exchange_modes_do_not_resume_http() {
    for (bool tunnel : {false, true}) {
        auto pair = loopback(); auto options = persistent(3); unsigned calls = 0;
        Handler handler = [&](const Request&) {
            ++calls; Response response;
            if (!tunnel) { response.status = 101; response.reason = "Switching Protocols"; }
            return response;
        };
        write_text(pair.client, tunnel
            ? "CONNECT localhost:80 HTTP/1.1\r\nHost: localhost\r\n\r\n"
            : "GET /upgrade HTTP/1.1\r\nHost: localhost\r\nConnection: upgrade\r\nUpgrade: local-test\r\n\r\n");
        const auto served = serve_connection(std::move(pair.accepted), handler, options);
        require(!served && served.error().code == ExchangeErrorCode::handler && calls == 1);
        require(served.error().operation.find("unsupported") != std::string::npos);
        ResponseReader reader(pair.client); reader.closed();
    }
}
} // namespace

int main() {
    sequential_requests_and_cap();
    buffered_none_fixed_chunked_and_following_request();
    default_and_connection_close_rules();
    http10_explicit_keep_alive();
    head_and_bodyless_response_boundaries();
    eof_between_requests_and_idle_timeout();
    partial_next_message_is_early_eof();
    invalid_next_head_and_handler_error_close();
    invalid_request_count_and_empty_eof();
    unsupported_exchange_modes_do_not_resume_http();
}
