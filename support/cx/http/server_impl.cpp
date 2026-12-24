// SPDX-License-Identifier: Apache-2.0

#include <cx/http/exchange.hpp>
#include <cx/http/websocket_session.hpp>
#include <cx/http/http2_server.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>
#include <cx/http/chunk_stream.hpp>
#include <cx/http/headers.hpp>
#include <cx/net/error.hpp>
#include <cx/net/tcp.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

constexpr std::size_t kMaxZeroNonEofReads = 8;

struct StreamGuard {
    ServerTransport& stream;
    bool closed = false;

    ~StreamGuard() {
        if (!closed) {
            static_cast<void>(stream.close());
        }
    }
};

char ascii_lower(char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return c;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

struct ConnectionOptions {
    bool close = false;
    bool keep_alive = false;
};

bool connection_token_character(unsigned char c) noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
        return true;
    switch (c) {
        case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
        case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
            return true;
        default: return false;
    }
}

std::optional<ConnectionOptions> connection_options(const Headers& headers) noexcept {
    ConnectionOptions result;
    for (const auto& field : headers.entries()) {
        if (!ascii_iequals(field.name, "connection")) continue;
        std::string_view rest = field.value;
        for (;;) {
            const auto comma = rest.find(',');
            const auto item = trim_ows(rest.substr(0, comma));
            for (const unsigned char ch : item)
                if (!connection_token_character(ch)) return std::nullopt;
            if (ascii_iequals(item, "close")) result.close = true;
            if (ascii_iequals(item, "keep-alive")) result.keep_alive = true;
            if (comma == std::string_view::npos) break;
            rest.remove_prefix(comma + 1);
        }
    }
    return result;
}

std::optional<std::uint64_t> parse_decimal_u64(std::string_view raw) noexcept {
    const std::string_view sv = trim_ows(raw);
    if (sv.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10u) {
            return std::nullopt;
        }
        value = value * 10u + digit;
    }
    return value;
}

std::string_view protocol_error_name(ProtocolErrorCode code) noexcept {
    switch (code) {
        case ProtocolErrorCode::limit_exceeded: return "limit_exceeded";
        case ProtocolErrorCode::malformed_line: return "malformed_line";
        case ProtocolErrorCode::malformed_version: return "malformed_version";
        case ProtocolErrorCode::malformed_method: return "malformed_method";
        case ProtocolErrorCode::malformed_target: return "malformed_target";
        case ProtocolErrorCode::malformed_status: return "malformed_status";
        case ProtocolErrorCode::malformed_header: return "malformed_header";
        case ProtocolErrorCode::invalid_content_length: return "invalid_content_length";
        case ProtocolErrorCode::conflicting_content_length: return "conflicting_content_length";
        case ProtocolErrorCode::unsupported_transfer_encoding: return "unsupported_transfer_encoding";
        case ProtocolErrorCode::ambiguous_framing: return "ambiguous_framing";
        case ProtocolErrorCode::invalid_framing: return "invalid_framing";
    }
    return "unknown";
}

std::string_view body_error_name(BodyErrorCode code) noexcept {
    switch (code) {
        case BodyErrorCode::invalid_plan: return "invalid_plan";
        case BodyErrorCode::decoded_limit: return "decoded_limit";
        case BodyErrorCode::malformed_chunk_size: return "malformed_chunk_size";
        case BodyErrorCode::chunk_size_overflow: return "chunk_size_overflow";
        case BodyErrorCode::malformed_chunk_data: return "malformed_chunk_data";
        case BodyErrorCode::malformed_trailer: return "malformed_trailer";
        case BodyErrorCode::trailer_limit: return "trailer_limit";
        case BodyErrorCode::early_eof: return "early_eof";
        case BodyErrorCode::bytes_after_message: return "bytes_after_message";
        case BodyErrorCode::already_failed: return "already_failed";
        case BodyErrorCode::already_complete: return "already_complete";
        case BodyErrorCode::text_invalid: return "text_invalid";
    }
    return "unknown";
}

ExchangeError map_request_head_error(ProtocolError err) {
    const ExchangeErrorCode mapped =
        err.code == ProtocolErrorCode::limit_exceeded
            ? ExchangeErrorCode::limit
            : ExchangeErrorCode::invalid_request;
    return ExchangeError{
        mapped,
        std::string("parse_request_head: ") + std::string(protocol_error_name(err.code)),
        0};
}

ExchangeError map_body_error(BodyError err) {
    ExchangeErrorCode mapped = ExchangeErrorCode::body;
    if (err.code == BodyErrorCode::decoded_limit || err.code == BodyErrorCode::trailer_limit) {
        mapped = ExchangeErrorCode::limit;
    } else if (err.code == BodyErrorCode::early_eof) {
        mapped = ExchangeErrorCode::early_eof;
    }
    return ExchangeError{
        mapped,
        std::string("decode_request_body: ") + std::string(body_error_name(err.code)),
        0};
}

ExchangeError map_response_header_error(HeaderError err, std::string_view context) {
    const ExchangeErrorCode mapped =
        (err == HeaderError::too_many_fields || err == HeaderError::too_many_bytes)
            ? ExchangeErrorCode::limit
            : ExchangeErrorCode::handler;
    return ExchangeError{mapped, std::string(context), 0};
}

Result<io::Read, ExchangeError> read_some_checked(ServerTransport& stream, MutableBytes buf) {
    for (std::size_t zero_reads = 0; zero_reads < kMaxZeroNonEofReads; ++zero_reads) {
        auto res = stream.read_some(buf);
        if (!res) {
            const auto& err = res.error();
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::read,
                err.operation.empty() ? std::string("read") : err.operation,
                err.native_error});
        }
        if (res->count > buf.size()) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::read, "read_some overflow", 0});
        }
        if (res->count > 0 || res->eof) {
            return *res;
        }
    }
    return std::unexpected(ExchangeError{
        ExchangeErrorCode::read, "read_some returned 0 without eof", 0});
}

Result<void, ExchangeError> write_all(ServerTransport& stream, Bytes data) {
    while (!data.empty()) {
        auto res = stream.write_some(data);
        if (!res) {
            const auto& err = res.error();
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::write,
                err.operation.empty() ? std::string("write") : err.operation,
                err.native_error});
        }
        const std::size_t written = *res;
        if (written == 0) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::write, "write_some returned 0", 0});
        }
        if (written > data.size()) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::write, "write_some overflow", 0});
        }
        data = data.subspan(written);
    }
    return {};
}

Result<void, ExchangeError> validate_options(const Handler& handler, const ServerOptions& options) {
    if (!handler) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler, "empty handler", 0});
    }
    if (options.read_chunk_bytes == 0) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::limit, "invalid read_chunk_bytes", 0});
    }
    if (options.head.max_head_bytes == 0 || options.head.max_line_bytes == 0) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::limit, "invalid head limits", 0});
    }
    if (options.max_response_bytes == 0) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::limit, "invalid max_response_bytes", 0});
    }
    if (options.max_requests_per_connection == 0) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::limit, "invalid max_requests_per_connection", 0});
    }
    return {};
}

struct ConnectionReadState {
    std::vector<std::byte> buffer;
    bool saw_eof = false;

    Bytes available() const noexcept { return Bytes(buffer.data(), buffer.size()); }
    void consume(std::size_t count) {
        buffer.erase(buffer.begin(), buffer.begin() + count);
    }
};

Result<std::optional<RequestHead>, ExchangeError> read_request_head(
    ServerTransport& stream,
    ConnectionReadState& state,
    const ServerOptions& options)
{
    for (;;) {
        if (!state.buffer.empty()) {
            auto parsed = parse_request_head(state.available(), options.head);
            if (!parsed) {
                return std::unexpected(map_request_head_error(parsed.error()));
            }
            if (parsed->has_value()) {
                RequestHead head = std::move(**parsed);
                if (head.consumed > state.buffer.size()) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::invalid_request,
                        "parse_request_head consumed out of bounds",
                        0});
                }
                state.consume(head.consumed);
                return std::optional<RequestHead>(std::move(head));
            }
        }

        if (state.saw_eof) {
            if (state.buffer.empty()) return std::optional<RequestHead>{};
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof,
                "read_request_head: incomplete head",
                0});
        }

        if (state.buffer.size() >= options.head.max_head_bytes) {
            std::byte probe{};
            auto r = read_some_checked(stream, MutableBytes(&probe, 1));
            if (!r) {
                return std::unexpected(r.error());
            }
            if (r->count == 0 && r->eof) {
                return std::unexpected(ExchangeError{
                    ExchangeErrorCode::early_eof,
                    "read_request_head: incomplete head",
                    0});
            }
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::limit,
                "request head exceeds max_head_bytes",
                0});
        }

        const std::size_t budget = options.head.max_head_bytes - state.buffer.size();
        const std::size_t to_read = std::min(options.read_chunk_bytes, budget);
        const std::size_t old_size = state.buffer.size();
        state.buffer.resize(old_size + to_read);

        auto r = read_some_checked(
            stream,
            MutableBytes(state.buffer.data() + old_size, to_read));
        if (!r) {
            return std::unexpected(r.error());
        }

        state.buffer.resize(old_size + r->count);
        state.saw_eof = r->eof;
    }
}

Result<std::vector<std::byte>, ExchangeError> read_request_body(
    ServerTransport& stream,
    const BodyPlan& plan,
    ConnectionReadState& state,
    const ServerOptions& options)
{
    if (plan.framing == Framing::close_delimited) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::invalid_request,
            "close-delimited request body is unsupported",
            0});
    }

    if (plan.framing == Framing::content_length) {
        if (plan.length > options.body.max_decoded_bytes) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::limit,
                "request body exceeds max_decoded_bytes",
                0});
        }
    } else if (plan.framing == Framing::chunked) {
        if (options.body.max_chunk_line_bytes == 0) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::limit,
                "invalid max_chunk_line_bytes",
                0});
        }
    }

    BodyDecoder decoder(plan, options.body);
    std::uint64_t remaining =
        plan.framing == Framing::content_length ? plan.length : 0;

    for (;;) {
        const auto available = state.available();
        auto step = decoder.feed(available, state.saw_eof);
        if (!step) return std::unexpected(map_body_error(step.error()));
        if (step->consumed > available.size() ||
            (plan.framing == Framing::content_length && step->consumed > remaining)) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::body, "decode_request_body consumed out of bounds", 0});
        }
        const auto available_size = available.size();
        state.consume(step->consumed);
        if (plan.framing == Framing::content_length) remaining -= step->consumed;
        if (step->complete) return std::move(decoder).take_bytes();
        if (step->consumed != available_size) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::body, "decode_request_body made incomplete progress", 0});
        }
        if (state.saw_eof) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof, "decode_request_body: early_eof", 0});
        }

        const std::size_t to_read = plan.framing == Framing::content_length
            ? static_cast<std::size_t>(std::min<std::uint64_t>(options.read_chunk_bytes, remaining))
            : options.read_chunk_bytes;
        if (to_read == 0) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::body, "decode_request_body: zero read budget", 0});
        }
        state.buffer.resize(to_read);
        auto r = read_some_checked(stream, MutableBytes(state.buffer.data(), to_read));
        if (!r) return std::unexpected(r.error());
        state.buffer.resize(r->count);
        state.saw_eof = r->eof;
    }
}

struct SerializedResponse {
    std::string head;
    Bytes body;
    bool keep_alive = false;
    bool streaming = false;
};

Result<SerializedResponse, ExchangeError> prepare_response(
    const Request& req,
    Response& resp,
    const ServerOptions& options,
    bool permit_keep_alive)
{
    if (resp.status >= 100u && resp.status <= 199u) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler, "informational and upgrade responses require an unsupported exchange mode", 0});
    }
    if (req.method == "CONNECT" && resp.status >= 200u && resp.status <= 299u) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler, "successful CONNECT requires an unsupported tunnel mode", 0});
    }
    const auto response_connection = connection_options(resp.headers);
    if (!response_connection) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler, "invalid response Connection token list", 0});
    }
    const bool keep_alive = permit_keep_alive && !response_connection->close;
    const bool has_stream = resp.stream.has_value();
    const bool is_no_cl_status =
        (resp.status >= 100u && resp.status <= 199u) || resp.status == 204u;
    const bool is_no_body_status = is_no_cl_status || resp.status == 304u;
    const bool is_head = (req.method == "HEAD");
    const bool streaming = has_stream && !is_no_body_status && !is_head;
    if (has_stream && !resp.body.empty()) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler, "response body and stream are mutually exclusive", 0});
    }
    if (streaming) {
        if (resp.status < 200u || resp.status > 599u) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "response stream requires a final status in 200..599", 0});
        }
        if (req.version != "HTTP/1.1" || resp.version != "HTTP/1.1") {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "response stream requires HTTP/1.1 request and response", 0});
        }
        if (!resp.stream->producer) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "empty response stream producer", 0});
        }
        if (resp.stream->max_producer_calls == 0) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::limit, "invalid response stream max_producer_calls", 0});
        }
    }
    std::size_t transfer_encoding_fields = 0;
    for (const auto& field : resp.headers.entries()) {
        if (ascii_iequals(field.name, "transfer-encoding")) {
            ++transfer_encoding_fields;
            if (!streaming || !ascii_iequals(trim_ows(field.value), "chunked") ||
                transfer_encoding_fields != 1) {
                return std::unexpected(ExchangeError{
                    ExchangeErrorCode::handler, "response Transfer-Encoding requires one chunked stream", 0});
            }
        }
    }

    std::optional<std::uint64_t> existing_cl;
    for (const auto& field : resp.headers.entries()) {
        if (!ascii_iequals(field.name, "content-length")) {
            continue;
        }
        const auto parsed = parse_decimal_u64(field.value);
        if (!parsed) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "invalid response Content-Length",
                0});
        }
        if (existing_cl && *existing_cl != *parsed) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "conflicting response Content-Length",
                0});
        }
        existing_cl = *parsed;
    }
    if (streaming) {
        if (existing_cl) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "response stream forbids Content-Length", 0});
        }
        auto set_te = resp.headers.set("Transfer-Encoding", "chunked");
        if (!set_te) return std::unexpected(map_response_header_error(
            set_te.error(), "set response Transfer-Encoding"));
        std::string trailer_names;
        for (const auto& field : resp.stream->trailers.entries()) {
            if (!trailer_names.empty()) trailer_names += ", ";
            trailer_names += field.name;
        }
        if (!trailer_names.empty()) {
            auto set_trailer = resp.headers.set("Trailer", trailer_names);
            if (!set_trailer) return std::unexpected(map_response_header_error(
                set_trailer.error(), "set response Trailer"));
        } else if (resp.headers.first("Trailer")) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "response Trailer requires owned stream trailers", 0});
        }
    } else if (has_stream) {
        // HEAD/204/304 never call the producer or emit a terminal chunk.
        resp.headers.erase("Trailer");
    }

    if (is_no_cl_status) {
        resp.headers.erase("Content-Length");
    } else if (is_no_body_status) {
        if (existing_cl && !resp.body.empty() && *existing_cl != resp.body.size()) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "incoherent response Content-Length",
                0});
        }
    } else if (streaming) {
        // The chunk sender supplies the complete transfer framing.
    } else if (has_stream && is_head) {
        // A HEAD response can retain explicit representation-length metadata,
        // but an unconsumed producer must not invent Content-Length: 0.
    } else if (is_head) {
        if (existing_cl) {
            if (!resp.body.empty() && *existing_cl != resp.body.size()) {
                return std::unexpected(ExchangeError{
                    ExchangeErrorCode::handler,
                    "incoherent response Content-Length",
                    0});
            }
        } else {
            auto set_cl = resp.headers.set(
                "Content-Length",
                std::to_string(resp.body.size()));
            if (!set_cl) {
                return std::unexpected(map_response_header_error(
                    set_cl.error(),
                    "set response Content-Length"));
            }
        }
    } else {
        if (existing_cl && *existing_cl != resp.body.size()) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "incoherent response Content-Length",
                0});
        }
        auto set_cl = resp.headers.set(
            "Content-Length",
            std::to_string(resp.body.size()));
        if (!set_cl) {
            return std::unexpected(map_response_header_error(
                set_cl.error(),
                "set response Content-Length"));
        }
    }

    auto set_conn = resp.headers.set("Connection", keep_alive ? "keep-alive" : "close");
    if (!set_conn) {
        return std::unexpected(map_response_header_error(
            set_conn.error(),
            "set response Connection"));
    }

    auto head_res = serialize_response_head(
        resp.status,
        resp.reason,
        resp.version,
        resp.headers);
    if (!head_res) {
        const ExchangeErrorCode mapped =
            head_res.error().code == ProtocolErrorCode::limit_exceeded
                ? ExchangeErrorCode::limit
                : ExchangeErrorCode::handler;
        return std::unexpected(ExchangeError{
            mapped,
            std::string("serialize_response_head: ") +
                std::string(protocol_error_name(head_res.error().code)),
            0});
    }

    Bytes wire_body{};
    if (!is_no_body_status && !is_head && !resp.body.empty()) {
        wire_body = Bytes(resp.body.data(), resp.body.size());
    }

    if (head_res->size() > options.max_response_bytes ||
        wire_body.size() > options.max_response_bytes - head_res->size()) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::limit,
            "response exceeds max_response_bytes",
            0});
    }

    return SerializedResponse{std::move(*head_res), wire_body, keep_alive, streaming};
}

Result<void, ExchangeError> send_response_stream(
    ServerTransport& socket, Response& response, const ServerOptions& options)
{
    auto& source = *response.stream;
    std::size_t calls = 0;
    bool producer_limit = false;
    ChunkProducer bounded = [&]() -> ChunkResult {
        if (calls >= source.max_producer_calls) {
            producer_limit = true;
            return std::unexpected(ProducerError{"response stream exceeded max_producer_calls", 0});
        }
        ++calls;
        try {
            return source.producer();
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& ex) {
            const char* message = ex.what();
            return std::unexpected(ProducerError{
                message && *message ? std::string("producer exception: ") + message : "producer exception", 0});
        } catch (...) {
            return std::unexpected(ProducerError{"producer unknown exception", 0});
        }
    };
    ChunkStreamOptions send_options;
    send_options.head = options.head;
    send_options.chunk = source.chunk;
    send_options.trailers = source.trailers;
    send_options.max_total_bytes = options.max_response_bytes;
    send_options.max_empty_chunks = source.max_producer_calls;
    ResponseHead head;
    head.status = response.status;
    head.reason = response.reason;
    head.version = response.version;
    head.headers = response.headers;
    auto sent = send_chunked_response(socket, std::move(head), bounded, std::move(send_options));
    if (sent) return {};

    const auto& error = sent.error();
    auto category = ExchangeErrorCode::handler;
    if (producer_limit || error.code == ChunkStreamErrorCode::limit_exceeded ||
        error.code == ChunkStreamErrorCode::head_too_large)
        category = ExchangeErrorCode::limit;
    else if (error.code == ChunkStreamErrorCode::write_failed || error.code == ChunkStreamErrorCode::zero_write)
        category = ExchangeErrorCode::write;
    std::string operation = "response stream: " + error.message;
    if (error.producer_error && error.producer_error->code != 0)
        operation += " (producer code " + std::to_string(error.producer_error->code) + ")";
    return std::unexpected(ExchangeError{category, std::move(operation), error.native_error});
}

} // namespace

Result<void, ExchangeError> serve_one(
    net::Listener& listener, const Handler& handler, ServerOptions options)
{
    if (auto valid=validate_options(handler,options); !valid)
        return std::unexpected(valid.error());
    auto accepted=listener.accept();
    if(!accepted) {
        const auto& err=accepted.error();
        return std::unexpected(ExchangeError{ExchangeErrorCode::accept,
            err.operation.empty()?std::string("accept"):err.operation, err.native_error});
    }
    return serve_connection(std::move(*accepted),handler,options);
}

Result<void, ExchangeError> serve_connection(
    ServerTransport stream, const Handler& handler, ServerOptions options)
{
    if(options.protocol==ServerProtocol::http2_prior_knowledge)
        return serve_http2_connection(std::move(stream),handler,options);
    StreamGuard guard{stream};
    if(auto valid=validate_options(handler,options); !valid) return std::unexpected(valid.error());
    if(options.read_timeout.count()<0 || options.write_timeout.count()<0)
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request,"negative HTTP socket timeout",0});
    if(options.read_timeout.count()>0) {
        auto timeout=stream.set_read_timeout(options.read_timeout);
        if(!timeout) return std::unexpected(ExchangeError{ExchangeErrorCode::read,timeout.error().operation,timeout.error().native_error});
    }
    if(options.write_timeout.count()>0) {
        auto timeout=stream.set_write_timeout(options.write_timeout);
        if(!timeout) return std::unexpected(ExchangeError{ExchangeErrorCode::write,timeout.error().operation,timeout.error().native_error});
    }

    ConnectionReadState state;
    for (std::size_t completed = 0; completed < options.max_requests_per_connection; ++completed) {
        if(options.cancellation.stop_requested()) break;
        auto next_head = read_request_head(stream, state, options);
        if (!next_head) return std::unexpected(next_head.error());
        if (!next_head->has_value()) {
            if (completed != 0) break; // A peer can finish an idle persistent connection.
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof, "read_request_head: empty eof", 0});
        }
        auto& head = **next_head;
        const auto request_connection = connection_options(head.headers);
        if (!request_connection) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::invalid_request, "invalid request Connection token list", 0});
        }
        auto body_res = read_request_body(stream, head.body, state, options);
        if (!body_res) return std::unexpected(body_res.error());

        Request req;
        req.method = std::move(head.method);
        req.target = std::move(head.target);
        req.version = std::move(head.version);
        req.headers = std::move(head.headers);
        req.body = std::move(*body_res);
        req.cancellation=options.cancellation;

        Response resp;
        try {
            resp = handler(req);
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& ex) {
            const char* msg = ex.what();
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                (msg && *msg) ? std::string("handler: ") + msg
                              : std::string("handler exception"), 0});
        } catch (...) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler, "handler unknown exception", 0});
        }

        ResponseDelivery delivery(resp.completion);
        if(resp.websocket) {
            if(resp.status!=101 || req.method!="GET" || req.version!="HTTP/1.1" ||
               resp.version!="HTTP/1.1" || !resp.body.empty() || resp.stream ||
               !resp.websocket->handler || !resp.headers.first("Sec-WebSocket-Accept"))
                return std::unexpected(ExchangeError{ExchangeErrorCode::handler,"invalid WebSocket upgrade response",0});
            resp.headers.erase("Content-Length");
            resp.headers.erase("Transfer-Encoding");
            auto wire=serialize_response_head(resp.status,resp.reason,resp.version,resp.headers);
            if(!wire) return std::unexpected(ExchangeError{ExchangeErrorCode::handler,"serialize WebSocket upgrade",0});
            if(wire->size()>options.max_response_bytes)
                return std::unexpected(ExchangeError{ExchangeErrorCode::limit,"WebSocket upgrade head limit",0});
            auto written=write_all(stream,std::as_bytes(std::span(wire->data(),wire->size())));
            if(!written) return std::unexpected(written.error());
            WebSocketSession session(stream,resp.websocket->limits,std::move(state.buffer),state.saw_eof,
                                     options.read_chunk_bytes,options.cancellation,
                                     std::string(resp.headers.first("Sec-WebSocket-Protocol").value_or("")));
            try {
                auto completed=resp.websocket->handler(session);
                if(!completed) {
                    if(completed.error().code == ExchangeErrorCode::handler &&
                       !session.close_sent() && !options.cancellation.stop_requested())
                        (void)session.close(1011);
                    return std::unexpected(completed.error());
                }
                if(!session.close_sent() && !options.cancellation.stop_requested()) {
                    auto closed=session.close();
                    if(!closed) return std::unexpected(closed.error());
                }
            } catch(const std::exception& error) {
                if(!session.close_sent() && !options.cancellation.stop_requested()) (void)session.close(1011);
                return std::unexpected(ExchangeError{ExchangeErrorCode::handler,"WebSocket handler: "+std::string(error.what()),0});
            } catch(...) {
                if(!session.close_sent() && !options.cancellation.stop_requested()) (void)session.close(1011);
                return std::unexpected(ExchangeError{ExchangeErrorCode::handler,"WebSocket handler exception",0});
            }
            resp.websocket.reset();
            static_cast<void>(delivery.complete());
            break;
        }

        const bool request_permits_keep_alive = !request_connection->close &&
            (req.version == "HTTP/1.1" ||
             (req.version == "HTTP/1.0" && request_connection->keep_alive));
        const bool permit_keep_alive = request_permits_keep_alive &&
            !options.cancellation.stop_requested() && completed + 1 < options.max_requests_per_connection &&
            !(state.saw_eof && state.buffer.empty());
        auto serialized = prepare_response(req, resp, options, permit_keep_alive);
        if (!serialized) return std::unexpected(serialized.error());

        if (serialized->streaming) {
            if (auto wr = send_response_stream(stream, resp, options); !wr)
                return std::unexpected(wr.error());
        } else {
            if (auto wr = write_all(stream, std::as_bytes(std::span<const char>(
                    serialized->head.data(), serialized->head.size()))); !wr)
                return std::unexpected(wr.error());
            if (!serialized->body.empty()) {
                if (auto wr = write_all(stream, serialized->body); !wr)
                    return std::unexpected(wr.error());
            }
        }
        // send_response_stream succeeds only after the terminal chunk and all
        // owned trailers; buffered/HEAD/no-body responses complete above too.
        if (resp.completion) resp.stream.reset();
        static_cast<void>(delivery.complete());
        // Buffered bytes are retained, but no next request or handler is consumed
        // until this complete response has been sent. Closing discards that tail.
        if (!serialized->keep_alive) break;
    }

    static_cast<void>(stream.shutdown_write());
    static_cast<void>(stream.close());
    guard.closed = true;
    return {};
}

Result<void, ExchangeError> serve_connection(net::TcpStream stream, const Handler& handler, ServerOptions options) {
    return serve_connection(ServerTransport{stream}, handler, std::move(options));
}

} // namespace cx::http
