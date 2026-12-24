// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_pending_call_group.hpp"
#include <memory>

namespace cx::ipc {
struct CapnpClientOptions {
    SessionOptions session{};
    // Counts and byte budgets also cover completed replies until take().
    RequestLimits requests{};
};

// Owns one explicitly supplied local MessageStream and its correlation state.
// The application chooses/connects the endpoint. There is no discovery or
// background work; use the client on one owning thread and pump it explicitly.
// Payloads are ordinary Cap'n Proto messages in CXIP/CXS1 application framing,
// not the standard Cap'n Proto RPC transport protocol.
class CapnpClient {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit CapnpClient(std::unique_ptr<Impl>);
public:
    static SessionResult<CapnpClient> from_stream(MessageStream, CapnpClientOptions = {});
    ~CapnpClient();
    CapnpClient(CapnpClient&&) noexcept;
    CapnpClient& operator=(CapnpClient&&) noexcept;
    CapnpClient(const CapnpClient&) = delete;
    CapnpClient& operator=(const CapnpClient&) = delete;

    SessionResult<std::uint64_t> submit(CapnpMethodId, ::cx::Bytes, std::stop_token = {});
    SessionResult<void> pump(std::stop_token = {});
    SessionResult<std::optional<::cx::Buffer>> take(std::uint64_t);
    SessionResult<bool> cancel(std::uint64_t, std::stop_token = {});
    // Pumps the same multiplexer, retaining any other calls' responses. A stop
    // request sends cancellation for this ID within the remaining call budget.
    // An exhausted deadline or failed cancellation write closes the connection.
    SessionResult<::cx::Buffer> call(CapnpMethodId, ::cx::Bytes, std::stop_token = {});

    // Completed replies survive explicit close until take or destruction.
    void close() noexcept;
    bool open() const noexcept;
    std::size_t pending() const noexcept;
    std::size_t retained() const noexcept;
    std::size_t retained_bytes() const noexcept;
};
} // namespace cx::ipc
