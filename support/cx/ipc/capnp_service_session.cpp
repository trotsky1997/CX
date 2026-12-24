// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service_session.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;

SessionResult<void> fault(SessionFault f) {
    return std::unexpected(SessionError{SessionDiagnostic{f, {}}});
}
SessionResult<void> diagnostic(SessionFault f, CapnpMethodId m) {
    return std::unexpected(SessionError{SessionDiagnostic{f, m}});
}
bool fits(std::size_t n, const SessionOptions& o) {
    return n <= o.max_message_bytes && n <= o.frames.max_payload &&
           n <= std::numeric_limits<std::uint32_t>::max() - capnp_session_header_bytes;
}
void put16(::cx::Buffer& b, std::size_t p, std::uint16_t v) {
    b.bytes().data()[p] = std::byte(v); b.bytes().data()[p + 1] = std::byte(v >> 8);
}
void put32(::cx::Buffer& b, std::size_t p, std::uint32_t v) {
    for (unsigned i = 0; i != 4; ++i) b.bytes().data()[p + i] = std::byte(v >> (i * 8));
}
void put64(::cx::Buffer& b, std::size_t p, std::uint64_t v) {
    for (unsigned i = 0; i != 8; ++i) b.bytes().data()[p + i] = std::byte(v >> (i * 8));
}
std::uint16_t get16(::cx::Bytes b, std::size_t p) {
    return std::uint16_t(std::to_integer<unsigned>(b[p])) |
           std::uint16_t(std::to_integer<unsigned>(b[p + 1]) << 8);
}
std::uint32_t get32(::cx::Bytes b, std::size_t p) {
    std::uint32_t v = 0; for (unsigned i = 0; i != 4; ++i) v |= std::uint32_t(std::to_integer<unsigned>(b[p + i])) << (i * 8); return v;
}
std::uint64_t get64(::cx::Bytes b, std::size_t p) {
    std::uint64_t v = 0; for (unsigned i = 0; i != 8; ++i) v |= std::uint64_t(std::to_integer<unsigned>(b[p + i])) << (i * 8); return v;
}
::cx::Buffer envelope(CapnpMethodId m, ::cx::Bytes bytes) {
    auto out = ::cx::Buffer::with_size(capnp_session_header_bytes + bytes.size());
    put32(out, 0, capnp_session_magic); put16(out, 4, capnp_session_version); put16(out, 6, 0);
    put64(out, 8, m.interface_id); put16(out, 16, m.method_id); put16(out, 18, 0);
    std::copy(bytes.begin(), bytes.end(), out.bytes().data() + capnp_session_header_bytes);
    return out;
}
struct Decoded { CapnpMethodId method; ::cx::Bytes bytes; };
std::expected<Decoded, SessionFault> decode(::cx::Bytes b, const SessionOptions& o) {
    if (b.size() > o.frames.max_payload || b.size() < capnp_session_header_bytes || !fits(b.size() - capnp_session_header_bytes, o))
        return std::unexpected(SessionFault::malformed_envelope);
    if (get32(b, 0) != capnp_session_magic || get16(b, 6) != 0 || get16(b, 18) != 0)
        return std::unexpected(SessionFault::malformed_envelope);
    if (get16(b, 4) != capnp_session_version) return std::unexpected(SessionFault::unsupported_version);
    CapnpMethodId m{get64(b, 8), get16(b, 16)};
    if (m.interface_id == 0) return std::unexpected(SessionFault::malformed_envelope);
    return Decoded{m, b.subspan(capnp_session_header_bytes)};
}
struct Budget {
    Clock::time_point end; std::stop_token stop;
    explicit Budget(Ms t, std::stop_token s) : end(Clock::now() + std::clamp(t, Ms{0}, Ms{300000})), stop(s) {}
    SessionFault check() const { return stop.stop_requested() ? SessionFault::cancelled :
        (Clock::now() >= end ? SessionFault::deadline : SessionFault::codec); }
    Ms remaining() const { return std::chrono::ceil<Ms>(std::max(Clock::duration::zero(), end - Clock::now())); }
};
SessionResult<Frame> receive(MessageStream& s, const Budget& b, std::stop_token stop) {
    if (stop.stop_requested()) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::cancelled, {}}});
    if (Clock::now() >= b.end) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::deadline, {}}});
    auto r = s.receive_for(b.remaining(), stop);
    if (!r) return std::unexpected(SessionError{r.error()});
    if (!*r) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::unexpected_eof, {}}});
    return std::move(**r);
}
SessionResult<void> send(MessageStream& s, const Frame& f, const Budget& b, std::stop_token stop) {
    if (stop.stop_requested()) return fault(SessionFault::cancelled);
    if (Clock::now() >= b.end) return fault(SessionFault::deadline);
    auto r = s.send_for(f, b.remaining(), stop);
    if (!r) return std::unexpected(SessionError{r.error()});
    return {};
}
} // namespace

SessionResult<::cx::Buffer> encode_capnp_session_message(CapnpMethodId method,::cx::Bytes bytes,SessionOptions options) {
    if(!method.interface_id)return std::unexpected(SessionError{SessionDiagnostic{SessionFault::invalid_id,method}});
    if(!fits(bytes.size(),options)||bytes.size()+capnp_session_header_bytes>options.frames.max_payload)
        return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_format,method}});
    return envelope(method,bytes);
}
SessionResult<CapnpSessionMessage> decode_capnp_session_message(::cx::Bytes bytes,SessionOptions options) {
    auto result=decode(bytes,options);
    if(!result)return std::unexpected(SessionError{SessionDiagnostic{result.error(),{}}});
    return CapnpSessionMessage{result->method,::cx::Buffer::copy(result->bytes)};
}

CapnpServiceSession::CapnpServiceSession(MessageStream& s, const CapnpServiceRegistry& r, SessionOptions o)
    : stream_(s), registry_(r), options_(o) {}

SessionResult<void> CapnpServiceSession::serve_next(std::stop_token stop) {
    if (options_.timeout <= Ms{0} || options_.timeout > Ms{300000}) return fault(SessionFault::invalid_timeout);
    Budget budget{options_.timeout, stop};
    auto incoming = receive(stream_, budget, stop);
    if (!incoming) return std::unexpected(incoming.error());
    Frame& req = *incoming;
    if(req.kind==FrameKind::cancel && req.id!=0)return {}; // synchronous calls can only be cancelled between requests
    if (req.kind != FrameKind::request) return fault(SessionFault::wrong_kind);
    if (req.id == 0) return fault(SessionFault::invalid_id);
    if (req.format != PayloadFormat::capnp || req.payload.size() > options_.frames.max_payload)
        return fault(SessionFault::wrong_format);
    auto body = decode(req.payload.bytes(), options_);
    if (!body) return fault(body.error());
    Frame decoded_request{req.kind,req.format,req.id,::cx::Buffer::copy(body->bytes)};
    auto result = registry_.dispatch(decoded_request, body->method, options_.frames, stop);
    if (!result) {
        const auto* d = std::get_if<RegistryDiagnostic>(&result.error());
        if (d && d->fault == RegistryFault::missing) {
            Frame error{FrameKind::error, PayloadFormat::bytes, req.id, {}};
            auto sent = send(stream_, error, budget, stop);
            if (!sent) return sent;
            return diagnostic(SessionFault::missing_method, body->method);
        }
        return std::unexpected(SessionError{result.error()});
    }
    auto payload = envelope(body->method, result->payload.bytes());
    if (payload.size() > options_.frames.max_payload) return fault(SessionFault::wrong_format);
    return send(stream_, Frame{FrameKind::response, PayloadFormat::capnp, req.id, std::move(payload)}, budget, stop);
}

SessionResult<::cx::Buffer> call_capnp_session(
    MessageStream& stream, std::uint64_t id, CapnpMethodId method, ::cx::Bytes message,
    SessionOptions options, std::stop_token stop) {
    if (options.timeout <= Ms{0} || options.timeout > Ms{300000}) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::invalid_timeout, method}});
    if (id == 0 || method.interface_id == 0) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::invalid_id, method}});
    if (!fits(message.size(), options) || message.size() + capnp_session_header_bytes > options.frames.max_payload)
        return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_format, method}});
    Budget budget{options.timeout, stop};
    Frame req{FrameKind::request, PayloadFormat::capnp, id, envelope(method, message)};
    auto sent = send(stream, req, budget, stop);
    if (!sent) return std::unexpected(sent.error());
    auto incoming = receive(stream, budget, stop);
    if (!incoming) return std::unexpected(incoming.error());
    if (incoming->id != id) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_id, method}});
    if (incoming->kind == FrameKind::error) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::remote_error, method}});
    if (incoming->kind != FrameKind::response) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_kind, method}});
    if (incoming->format != PayloadFormat::capnp) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_format, method}});
    auto body = decode(incoming->payload.bytes(), options);
    if (!body) return std::unexpected(SessionError{SessionDiagnostic{body.error(), method}});
    if (!(body->method == method)) return std::unexpected(SessionError{SessionDiagnostic{SessionFault::wrong_format, body->method}});
    return ::cx::Buffer::copy(body->bytes);
}

} // namespace cx::ipc
