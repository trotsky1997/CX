// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/capnp_service_registry.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <stop_token>
#include <variant>

namespace cx::ipc {

// Version 1 session envelope, carried inside a CXIP capnp-format frame:
// little-endian u32 magic "CXS1", u16 version (1), u16 reserved (0),
// u64 interface ID, u16 method ID, u16 reserved (0), then Cap'n Proto bytes.
// The CXIP frame ID remains the request/response correlation ID.
inline constexpr std::uint32_t capnp_session_magic = 0x31535843u;
inline constexpr std::uint16_t capnp_session_version = 1;
inline constexpr std::size_t capnp_session_header_bytes = 20;

enum class SessionFault {
    invalid_timeout, cancelled, deadline, unexpected_eof, wrong_kind,
    wrong_id, wrong_format, invalid_id, malformed_envelope, unsupported_version,
    missing_method, remote_error, codec
};
struct SessionDiagnostic {
    SessionFault fault;
    CapnpMethodId method{};
};
using SessionError = std::variant<Error, ServiceError, RegistryError, SessionDiagnostic>;
template<class T> using SessionResult = std::expected<T, SessionError>;

struct SessionOptions {
    std::chrono::milliseconds timeout{5000};
    FrameLimits frames{};
    std::size_t max_message_bytes = 16u * 1024u * 1024u;
};

struct CapnpSessionMessage {
    CapnpMethodId method;
    ::cx::Buffer payload;
};
SessionResult<::cx::Buffer> encode_capnp_session_message(CapnpMethodId, ::cx::Bytes, SessionOptions={});
SessionResult<CapnpSessionMessage> decode_capnp_session_message(::cx::Bytes, SessionOptions={});

// Caller retains ownership of stream, dispatcher and registry. This sequential
// session consumes one request and writes one response per serve_next call.
class CapnpServiceSession {
    MessageStream& stream_;
    const CapnpServiceRegistry& registry_;
    SessionOptions options_;
public:
    CapnpServiceSession(MessageStream&, const CapnpServiceRegistry&, SessionOptions = {});
    SessionResult<void> serve_next(std::stop_token = {});
};

// One correlated local call on a caller-owned stream. The caller must serialize
// access to the stream and use an explicitly selected same-user local endpoint.
SessionResult<::cx::Buffer> call_capnp_session(
    MessageStream&, std::uint64_t id, CapnpMethodId, ::cx::Bytes message,
    SessionOptions = {}, std::stop_token = {});

} // namespace cx::ipc
