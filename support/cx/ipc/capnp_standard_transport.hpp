// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <cx/model/capnp_rpc_wire_contract.hpp>
#include <chrono>
#include <memory>
#include <stop_token>

namespace cx::ipc {

// Standard unpacked Cap'n Proto RPC messages on one local byte stream.
// The caller supplies a connected stream established with same_user enabled.
// Operations, including destruction, belong to one owning thread.
class CapnpStandardTransport {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit CapnpStandardTransport(std::unique_ptr<Impl>);
public:
    // Takes ownership of the connection. No endpoint is opened or discovered.
    static Result<CapnpStandardTransport> from_connection(
        Connection, ::cx::model::capnp::impl::Limits = {});
    ~CapnpStandardTransport();
    CapnpStandardTransport(CapnpStandardTransport&&) noexcept;
    CapnpStandardTransport& operator=(CapnpStandardTransport&&) noexcept;
    CapnpStandardTransport(const CapnpStandardTransport&) = delete;
    CapnpStandardTransport& operator=(const CapnpStandardTransport&) = delete;

    // A single deadline covers the entire operation. A failed partial send
    // closes the stream because the peer cannot recover the frame boundary.
    Result<void> send(const ::cx::model::capnp::rpc::standard::Message&,
                      std::chrono::milliseconds timeout, std::stop_token = {});
    // Timeouts and cancellation retain incomplete incoming frames for the next
    // receive. Clean EOF reports closed; EOF inside a frame reports invalid_frame.
    Result<::cx::model::capnp::rpc::standard::Message> receive(
        std::chrono::milliseconds timeout, std::stop_token = {});
    void close() noexcept;
    bool open() const noexcept;
};

} // namespace cx::ipc
