// SPDX-License-Identifier: Apache-2.0

#include <cx/http/exchange.hpp>
#include <cx/http/body.hpp>
#include <cx/http/codec.hpp>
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
    net::TcpStream& stream;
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

Result<io::Read, ExchangeError> read_some_checked(net::TcpStream& stream, MutableBytes buf) {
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

Result<void, ExchangeError> write_all(net::TcpStream& stream, Bytes data) {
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
    return {};
}

struct ParsedHeadState {
    RequestHead head;
    std::vector<std::byte> buffer;
    bool saw_eof = false;
};

Result<ParsedHeadState, ExchangeError> read_request_head(
    net::TcpStream& stream,
    const ServerOptions& options)
{
    ParsedHeadState state;
    for (;;) {
        if (!state.buffer.empty()) {
            auto parsed = parse_request_head(
                Bytes(state.buffer.data(), state.buffer.size()),
                options.head);
            if (!parsed) {
                return std::unexpected(map_request_head_error(parsed.error()));
            }
            if (parsed->has_value()) {
                state.head = std::move(**parsed);
                if (state.head.consumed > state.buffer.size()) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::invalid_request,
                        "parse_request_head consumed out of bounds",
                        0});
                }
                return state;
            }
        }

        if (state.saw_eof) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof,
                state.buffer.empty() ? std::string("read_request_head: empty eof")
                                     : std::string("read_request_head: incomplete head"),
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
        if (r->count == 0 && state.saw_eof) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof,
                state.buffer.empty() ? std::string("read_request_head: empty eof")
                                     : std::string("read_request_head: incomplete head"),
                0});
        }
    }
}

Result<std::vector<std::byte>, ExchangeError> read_request_body(
    net::TcpStream& stream,
    const BodyPlan& plan,
    Bytes leftover,
    bool saw_eof,
    const ServerOptions& options)
{
    if (plan.framing == Framing::none) {
        return std::vector<std::byte>{};
    }

    if (plan.framing == Framing::content_length) {
        if (plan.length > options.body.max_decoded_bytes) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::limit,
                "request body exceeds max_decoded_bytes",
                0});
        }
        if (plan.length == 0) {
            return std::vector<std::byte>{};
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
    bool complete = false;
    std::uint64_t remaining =
        plan.framing == Framing::content_length ? plan.length : 0;

    if (!leftover.empty()) {
        Bytes initial = leftover;
        if (plan.framing == Framing::content_length) {
            const std::size_t take = static_cast<std::size_t>(
                std::min<std::uint64_t>(leftover.size(), remaining));
            initial = leftover.subspan(0, take);
            remaining -= take;
        }
        if (!initial.empty()) {
            auto step = decoder.feed(initial, false);
            if (!step) {
                return std::unexpected(map_body_error(step.error()));
            }
            complete = step->complete;
        }
    }

    if (!complete && saw_eof) {
        auto step = decoder.feed({}, true);
        if (!step) {
            return std::unexpected(map_body_error(step.error()));
        }
        complete = step->complete;
        if (!complete) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::early_eof,
                "decode_request_body: early_eof",
                0});
        }
    }

    if (!complete && plan.framing == Framing::content_length && remaining == 0) {
        auto step = decoder.feed({}, true);
        if (!step) {
            return std::unexpected(map_body_error(step.error()));
        }
        if (!step->complete) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::body,
                "decode_request_body: incomplete content_length body",
                0});
        }
        complete = true;
    }

    if (!complete) {
        const std::size_t buf_size =
            plan.framing == Framing::content_length
                ? static_cast<std::size_t>(
                      std::min<std::uint64_t>(options.read_chunk_bytes, remaining))
                : options.read_chunk_bytes;
        std::vector<std::byte> chunk(buf_size);

        while (!complete) {
            const std::size_t to_read =
                plan.framing == Framing::content_length
                    ? static_cast<std::size_t>(
                          std::min<std::uint64_t>(chunk.size(), remaining))
                    : chunk.size();
            if (to_read == 0) {
                return std::unexpected(ExchangeError{
                    ExchangeErrorCode::body,
                    "decode_request_body: zero read budget",
                    0});
            }

            auto r = read_some_checked(stream, MutableBytes(chunk.data(), to_read));
            if (!r) {
                return std::unexpected(r.error());
            }
            saw_eof = r->eof;

            if (r->count > 0) {
                if (plan.framing == Framing::content_length) {
                    remaining -= r->count;
                }
                auto step = decoder.feed(Bytes(chunk.data(), r->count), false);
                if (!step) {
                    return std::unexpected(map_body_error(step.error()));
                }
                complete = step->complete;
                if (complete) {
                    break;
                }
            }

            if (saw_eof) {
                auto step = decoder.feed({}, true);
                if (!step) {
                    return std::unexpected(map_body_error(step.error()));
                }
                complete = step->complete;
                if (!complete) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::early_eof,
                        "decode_request_body: early_eof",
                        0});
                }
                break;
            }

            if (plan.framing == Framing::content_length && remaining == 0) {
                auto step = decoder.feed({}, true);
                if (!step) {
                    return std::unexpected(map_body_error(step.error()));
                }
                complete = step->complete;
                if (!complete) {
                    return std::unexpected(ExchangeError{
                        ExchangeErrorCode::body,
                        "decode_request_body: incomplete content_length body",
                        0});
                }
                break;
            }
        }
    }

    return std::move(decoder).take_bytes();
}

struct SerializedResponse {
    std::string head;
    Bytes body;
};

Result<SerializedResponse, ExchangeError> prepare_response(
    const Request& req,
    Response& resp,
    const ServerOptions& options)
{
    for (const auto& field : resp.headers.entries()) {
        if (ascii_iequals(field.name, "transfer-encoding")) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "response Transfer-Encoding is forbidden",
                0});
        }
    }

    const bool is_no_cl_status =
        (resp.status >= 100u && resp.status <= 199u) || resp.status == 204u;
    const bool is_no_body_status = is_no_cl_status || resp.status == 304u;
    const bool is_head = (req.method == "HEAD");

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

    if (is_no_cl_status) {
        resp.headers.erase("Content-Length");
    } else if (is_no_body_status) {
        if (existing_cl && !resp.body.empty() && *existing_cl != resp.body.size()) {
            return std::unexpected(ExchangeError{
                ExchangeErrorCode::handler,
                "incoherent response Content-Length",
                0});
        }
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

    auto set_conn = resp.headers.set("Connection", "close");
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

    return SerializedResponse{std::move(*head_res), wire_body};
}

} // namespace

Result<void, ExchangeError> serve_one(
    net::Listener& listener,
    const Handler& handler,
    ServerOptions options)
{
    if (auto valid = validate_options(handler, options); !valid) {
        return std::unexpected(valid.error());
    }

    auto accepted = listener.accept();
    if (!accepted) {
        const auto& err = accepted.error();
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::accept,
            err.operation.empty() ? std::string("accept") : err.operation,
            err.native_error});
    }

    net::TcpStream stream = std::move(*accepted);
    StreamGuard guard{stream};

    auto head_state = read_request_head(stream, options);
    if (!head_state) {
        return std::unexpected(head_state.error());
    }

    const Bytes leftover(
        head_state->buffer.data() + head_state->head.consumed,
        head_state->buffer.size() - head_state->head.consumed);

    auto body_res = read_request_body(
        stream,
        head_state->head.body,
        leftover,
        head_state->saw_eof,
        options);
    if (!body_res) {
        return std::unexpected(body_res.error());
    }

    Request req;
    req.method = std::move(head_state->head.method);
    req.target = std::move(head_state->head.target);
    req.version = std::move(head_state->head.version);
    req.headers = std::move(head_state->head.headers);
    req.body = std::move(*body_res);
    head_state->buffer.clear();
    head_state->buffer.shrink_to_fit();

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
                          : std::string("handler exception"),
            0});
    } catch (...) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::handler,
            "handler unknown exception",
            0});
    }

    auto serialized = prepare_response(req, resp, options);
    if (!serialized) {
        return std::unexpected(serialized.error());
    }

    if (auto wr = write_all(
            stream,
            std::as_bytes(std::span<const char>(serialized->head.data(), serialized->head.size())));
        !wr) {
        return std::unexpected(wr.error());
    }

    if (!serialized->body.empty()) {
        if (auto wr = write_all(stream, serialized->body); !wr) {
            return std::unexpected(wr.error());
        }
    }

    static_cast<void>(stream.shutdown_write());
    static_cast<void>(stream.close());
    guard.closed = true;
    return {};
}

} // namespace cx::http
