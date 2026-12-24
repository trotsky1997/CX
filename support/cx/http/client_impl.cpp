// SPDX-License-Identifier: Apache-2.0

#include <cx/http/exchange.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>
#include <cx/http/headers.hpp>
#include <cx/http/url.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/error.hpp>
#include <cx/net/resolve.hpp>
#include <cx/net/tcp.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

constexpr std::size_t kClientMaxInformationalResponses = 16;
constexpr std::size_t kClientMaxReadChunkBytes = 1024u * 1024u;
constexpr std::size_t kClientCompactThresholdBytes = 4096;

struct ClientNormalizedHost {
    std::string connect_host;
    std::string header_host;
};

struct ClientPendingBuffer {
    std::vector<std::byte> storage;
    std::size_t offset = 0;

    std::span<const std::byte> available() const noexcept {
        return std::span<const std::byte>(storage).subspan(offset);
    }

    void consume(std::size_t count) noexcept {
        offset += count;
        if (offset >= storage.size()) {
            storage.clear();
            offset = 0;
            return;
        }
        if (offset >= kClientCompactThresholdBytes || offset * 2u >= storage.size()) {
            storage.erase(storage.begin(),
                          storage.begin() + static_cast<std::ptrdiff_t>(offset));
            offset = 0;
        }
    }

    void append(std::span<const std::byte> bytes) {
        if (!bytes.empty()) {
            storage.insert(storage.end(), bytes.begin(), bytes.end());
        }
    }
};

char client_ascii_tolower(char ch) noexcept {
    const auto u = static_cast<unsigned char>(ch);
    if (u >= static_cast<unsigned char>('A') && u <= static_cast<unsigned char>('Z')) {
        return static_cast<char>(u - static_cast<unsigned char>('A') + static_cast<unsigned char>('a'));
    }
    return ch;
}

bool client_ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (client_ascii_tolower(a[i]) != client_ascii_tolower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string_view client_trim_ows(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

bool client_contains_connection_token(const Headers& headers, std::string_view token) {
    const auto values = headers.all("Connection");
    for (const std::string_view value : values) {
        std::size_t pos = 0;
        while (pos <= value.size()) {
            const std::size_t comma = value.find(',', pos);
            const std::size_t end = (comma == std::string_view::npos) ? value.size() : comma;
            const std::string_view part = client_trim_ows(value.substr(pos, end - pos));
            if (client_ascii_iequals(part, token)) {
                return true;
            }
            if (comma == std::string_view::npos) {
                break;
            }
            pos = comma + 1;
        }
    }
    return false;
}

bool client_has_ctl(std::string_view s) noexcept {
    for (const char ch : s) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x20u || u == 0x7Fu) {
            return true;
        }
    }
    return false;
}

std::optional<ClientNormalizedHost> client_normalize_host(std::string_view raw_host) {
    if (raw_host.empty() || client_has_ctl(raw_host)) {
        return std::nullopt;
    }
    if (raw_host.front() == '[') {
        if (raw_host.size() < 3 || raw_host.back() != ']') {
            return std::nullopt;
        }
        const std::string_view inner = raw_host.substr(1, raw_host.size() - 2);
        if (inner.find('[') != std::string_view::npos ||
            inner.find(']') != std::string_view::npos) {
            return std::nullopt;
        }
        return ClientNormalizedHost{std::string(inner), std::string(raw_host)};
    }
    if (raw_host.find('[') != std::string_view::npos ||
        raw_host.find(']') != std::string_view::npos) {
        return std::nullopt;
    }
    if (raw_host.find(':') != std::string_view::npos) {
        std::string bracketed;
        bracketed.reserve(raw_host.size() + 2);
        bracketed.push_back('[');
        bracketed.append(raw_host);
        bracketed.push_back(']');
        return ClientNormalizedHost{std::string(raw_host), std::move(bracketed)};
    }
    return ClientNormalizedHost{std::string(raw_host), std::string(raw_host)};
}

bool client_is_nobody_status(std::string_view method, unsigned status) noexcept {
    if (client_ascii_iequals(method, "HEAD")) {
        return true;
    }
    if (status == 204u || status == 304u) {
        return true;
    }
    return status >= 100u && status < 200u;
}

ExchangeError client_map_protocol_error(ProtocolErrorCode code, std::string_view operation,
                                        ExchangeErrorCode default_code) {
    if (code == ProtocolErrorCode::limit_exceeded) {
        return ExchangeError{ExchangeErrorCode::limit, std::string(operation), 0};
    }
    return ExchangeError{default_code, std::string(operation), 0};
}

ExchangeError client_map_header_error(HeaderError err, std::string_view operation) {
    if (err == HeaderError::too_many_fields || err == HeaderError::too_many_bytes) {
        return ExchangeError{ExchangeErrorCode::limit, std::string(operation), 0};
    }
    return ExchangeError{ExchangeErrorCode::invalid_request, std::string(operation), 0};
}

ExchangeError client_map_body_error(BodyError err, std::string_view operation) {
    switch (err.code) {
    case BodyErrorCode::early_eof:
        return ExchangeError{ExchangeErrorCode::early_eof, std::string(operation), 0};
    case BodyErrorCode::decoded_limit:
    case BodyErrorCode::trailer_limit:
        return ExchangeError{ExchangeErrorCode::limit, std::string(operation), 0};
    default:
        return ExchangeError{ExchangeErrorCode::body, std::string(operation), 0};
    }
}

Result<std::string, ExchangeError> client_prepare_request_head(
    const Url& url, Request& req, const ClientOptions& options,
    ClientNormalizedHost& out_host) {
    if (url.secure() || client_ascii_iequals(url.scheme(), "https")) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::unsupported_tls, "request", 0});
    }
    if (!client_ascii_iequals(url.scheme(), "http")) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "scheme", 0});
    }
    if (url.port() == 0u) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "port", 0});
    }
    if (options.read_chunk_bytes == 0u || options.head.max_head_bytes == 0u) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "options", 0});
    }
    if (req.method.empty() || client_ascii_iequals(req.method, "CONNECT")) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "method", 0});
    }
    if (req.version != "HTTP/1.1") {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "version", 0});
    }
    if (req.headers.first("Upgrade").has_value() ||
        client_contains_connection_token(req.headers, "upgrade")) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "upgrade", 0});
    }
    if (req.body.size() > options.max_request_bytes) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::limit, "request_body", 0});
    }

    auto normalized = client_normalize_host(url.host());
    if (!normalized) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "host", 0});
    }
    out_host = std::move(*normalized);

    std::string target = url.request_target();
    if (target.empty()) {
        target = "/";
    }

    req.headers.erase("Transfer-Encoding");
    req.headers.erase("TE");

    std::string host_header = out_host.header_host;
    if (url.explicit_port() || url.port() != 80u) {
        host_header.push_back(':');
        host_header += std::to_string(url.port());
    }
    if (auto res = req.headers.set("Host", host_header); !res) {
        return std::unexpected(client_map_header_error(res.error(), "headers"));
    }
    if (auto res = req.headers.set("Connection", "close"); !res) {
        return std::unexpected(client_map_header_error(res.error(), "headers"));
    }

    if (!req.body.empty()) {
        if (auto res = req.headers.set("Content-Length", std::to_string(req.body.size())); !res) {
            return std::unexpected(client_map_header_error(res.error(), "headers"));
        }
    } else if (client_ascii_iequals(req.method, "POST") ||
               client_ascii_iequals(req.method, "PUT") ||
               client_ascii_iequals(req.method, "PATCH")) {
        if (auto res = req.headers.set("Content-Length", "0"); !res) {
            return std::unexpected(client_map_header_error(res.error(), "headers"));
        }
    } else {
        req.headers.erase("Content-Length");
    }

    auto serialized = serialize_request_head(req.method, target, req.version, req.headers);
    if (!serialized) {
        return std::unexpected(client_map_protocol_error(
            serialized.error().code, "serialize_request_head", ExchangeErrorCode::invalid_request));
    }
    return std::move(*serialized);
}

Result<std::vector<net::Endpoint>, ExchangeError> client_resolve_endpoints(
    const ClientNormalizedHost& host, std::uint16_t port) {
    std::string endpoint_text = host.header_host;
    endpoint_text.push_back(':');
    endpoint_text += std::to_string(port);

    if (auto ep_tv = TextView::check(endpoint_text); ep_tv) {
        if (auto parsed = net::Endpoint::parse(*ep_tv); parsed) {
            return std::vector<net::Endpoint>{*parsed};
        }
    }

    auto host_tv = TextView::check(host.connect_host);
    if (!host_tv) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::resolve, "resolve", 0});
    }
    auto report = net::resolve(*host_tv, port);
    if (!report) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::resolve, "resolve", report.error().system_code});
    }
    if (report->endpoints.empty()) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::resolve, "resolve", 0});
    }
    return std::move(report->endpoints);
}

Result<net::TcpStream, ExchangeError> client_connect_first(
    std::span<const net::Endpoint> endpoints) {
    net::NetError last_error{"connect", "connect", 0};
    for (const net::Endpoint& ep : endpoints) {
        auto conn = net::connect(ep);
        if (conn) {
            return std::move(*conn);
        }
        last_error = conn.error();
    }
    return std::unexpected(ExchangeError{
        ExchangeErrorCode::connect,
        last_error.operation.empty() ? std::string("connect") : std::move(last_error.operation),
        last_error.native_error,
    });
}

Result<void, ExchangeError> client_write_all(
    net::TcpStream& stream, Bytes data, std::string_view operation,std::stop_token stop={}) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        if(stop.stop_requested())return std::unexpected(ExchangeError{ExchangeErrorCode::write,"cancelled",0});
        auto written = stream.write_some(data.subspan(offset));
        if (!written) {
            const auto& err = written.error();
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::write,
                err.operation.empty() ? std::string(operation) : err.operation,
                err.native_error,
            });
        }
        if (*written == 0u || *written > data.size() - offset) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::write, std::string(operation), 0});
        }
        offset += *written;
    }
    return {};
}

Result<void, ExchangeError> client_read_into(
    net::TcpStream& stream, std::span<std::byte> scratch,
    ClientPendingBuffer& pending, bool& stream_eof,std::stop_token stop={}) {
    if(stop.stop_requested())return std::unexpected(ExchangeError{ExchangeErrorCode::read,"cancelled",0});
    auto rd = stream.read_some(scratch);
    if (!rd) {
        const auto& err = rd.error();
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::read,
            err.operation.empty() ? std::string("read_some") : err.operation,
            err.native_error,
        });
    }
    if (rd->count > scratch.size()) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::read, "read_some", 0});
    }
    if (rd->count == 0u && !rd->eof) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::read, "read_some", 0});
    }
    if (rd->count > 0u) {
        pending.append(std::span<const std::byte>(scratch.data(), rd->count));
    }
    stream_eof = rd->eof;
    return {};
}

Result<ResponseHead, ExchangeError> client_read_final_head(
    net::TcpStream& stream, const ClientOptions& options,
    std::span<std::byte> scratch, ClientPendingBuffer& pending, bool& stream_eof) {
    std::size_t informational_count = 0;
    while (true) {
        const auto available = pending.available();
        if (!available.empty()) {
            auto parsed = parse_response_head(available, options.head);
            if (!parsed) {
                return std::unexpected(client_map_protocol_error(
                    parsed.error().code, "response_head", ExchangeErrorCode::head));
            }
            if (parsed->has_value()) {
                ResponseHead head = std::move(**parsed);
                pending.consume(head.consumed);

                if (head.status == 101u) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::head, "switching_protocols", 0});
                }
                if (head.status >= 100u && head.status < 200u) {
                    if (informational_count >= kClientMaxInformationalResponses) {
                        return std::unexpected(ExchangeError{
                            ExchangeErrorCode::limit, "informational_responses", 0});
                    }
                    ++informational_count;
                    continue;
                }
                if (head.status < 100u) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::head, "response_status", 0});
                }
                return head;
            }
            if (available.size() >= options.head.max_head_bytes) {
                return std::unexpected(ExchangeError{
                    ExchangeErrorCode::limit, "response_head", 0});
            }
        }

        if (stream_eof) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof, "response_head", 0});
        }

        const std::size_t head_room = options.head.max_head_bytes - available.size();
        const std::size_t to_read = std::min(scratch.size(), head_room);
        if (auto res = client_read_into(stream, scratch.subspan(0, to_read), pending, stream_eof, options.cancellation); !res) {
            return std::unexpected(res.error());
        }
    }
}

struct ClientBodyReader {
    net::TcpStream stream;
    BodyDecoder decoder;
    std::vector<std::byte> scratch;
    ClientPendingBuffer pending;
    bool stream_eof;
    std::stop_token stop;
    bool first_feed = true;
    bool complete = false;

    Result<BodyStep, ExchangeError> read() {
        for (;;) {
            const auto available = pending.available();
            if (first_feed || !available.empty() || stream_eof) {
                auto step = decoder.feed(available, stream_eof);
                if (!step) return std::unexpected(client_map_body_error(step.error(), "response_body"));
                first_feed = false;
                if (step->consumed > available.size())
                    return std::unexpected(ExchangeError{ExchangeErrorCode::body, "response_body", 0});
                pending.consume(step->consumed);
                complete = step->complete;
                if (complete) return *step;
                if (stream_eof)
                    return std::unexpected(ExchangeError{ExchangeErrorCode::early_eof, "response_body", 0});
                if (step->produced) return *step;
                if (!pending.available().empty()) {
                    if (step->consumed == 0)
                        return std::unexpected(ExchangeError{ExchangeErrorCode::body, "response_body", 0});
                    continue;
                }
            }
            auto received = client_read_into(stream, scratch, pending, stream_eof, stop);
            if (!received) return std::unexpected(received.error());
        }
    }
};

bool client_event_stream(const Headers& headers) {
    const auto content_type = headers.first("Content-Type");
    if (!content_type) return false;
    const auto type = content_type->substr(0, content_type->find(';'));
    return client_ascii_iequals(client_trim_ows(type), "text/event-stream");
}

} // namespace

Result<Response, ExchangeError> request(const Url& url, Request req, ClientOptions options) {
    if(options.cancellation.stop_requested())return std::unexpected(ExchangeError{ExchangeErrorCode::connect,"cancelled",0});
    ClientNormalizedHost host;
    auto serialized_head = client_prepare_request_head(url, req, options, host);
    if (!serialized_head) {
        return std::unexpected(serialized_head.error());
    }

    auto endpoints = client_resolve_endpoints(host, url.port());
    if (!endpoints) {
        return std::unexpected(endpoints.error());
    }

    auto stream = client_connect_first(*endpoints);
    if (!stream) {
        return std::unexpected(stream.error());
    }

    if(options.read_timeout.count()>0){
        auto timeout=stream->set_read_timeout(options.read_timeout);
        if(!timeout)return std::unexpected(ExchangeError{ExchangeErrorCode::read,timeout.error().operation,timeout.error().native_error});
    }
    if(options.write_timeout.count()>0){
        auto timeout=stream->set_write_timeout(options.write_timeout);
        if(!timeout)return std::unexpected(ExchangeError{ExchangeErrorCode::write,timeout.error().operation,timeout.error().native_error});
    }
    const auto head_bytes = std::as_bytes(std::span<const char>(serialized_head->data(), serialized_head->size()));
    if (auto wr = client_write_all(*stream, head_bytes, "write_head",options.cancellation); !wr) {
        return std::unexpected(wr.error());
    }
    if (!req.body.empty()) {
        if (auto wr = client_write_all(*stream, Bytes(req.body), "write_body",options.cancellation); !wr) {
            return std::unexpected(wr.error());
        }
    }

    const std::size_t chunk_size = std::min(options.read_chunk_bytes, kClientMaxReadChunkBytes);
    std::vector<std::byte> scratch(chunk_size);
    ClientPendingBuffer pending;
    bool stream_eof = false;

    auto head = client_read_final_head(*stream, options, scratch, pending, stream_eof);
    if (!head) {
        return std::unexpected(head.error());
    }

    Response response;
    response.status = head->status;
    response.reason = std::move(head->reason);
    response.version = std::move(head->version);
    response.headers = std::move(head->headers);
    if (client_is_nobody_status(req.method, response.status) || head->body.framing == Framing::none)
        return response;

    ClientBodyReader reader{
        std::move(*stream), BodyDecoder(head->body, options.body), std::move(scratch),
        std::move(pending), stream_eof, options.cancellation};
    if (options.stream_event_responses && client_event_stream(response.headers)) {
        response.headers.erase("Content-Length");
        response.headers.erase("Transfer-Encoding");
        response.headers.erase("Trailer");
        response.stream = ResponseStream::own([reader = std::move(reader)]() mutable -> ChunkResult {
            if (reader.complete) return std::optional<std::vector<std::byte>>{};
            auto step = reader.read();
            if (!step)
                return std::unexpected(ProducerError{step.error().operation, step.error().native_error});
            if (!step->produced) return std::optional<std::vector<std::byte>>{};
            return std::optional{reader.decoder.take_available()};
        });
        return response;
    }
    while (!reader.complete) {
        auto step = reader.read();
        if (!step) return std::unexpected(step.error());
    }
    response.body = std::move(reader.decoder).take_bytes();
    return response;
}

} // namespace cx::http
