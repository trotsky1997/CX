// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_rpc_standard_client.hpp>
#include <cx/model/capnp_rpc_standard_dispatch.hpp>

#include <cstddef>
#include <deque>
#include <stop_token>

namespace cx::model::capnp::rpc::standard {

// One serialized, caller-owned connection. The table must outlive the session.
// Calls into the session and its client must not be made concurrently or from
// a capability callback. The session never opens a transport or discovers a service.
class StandardLocalSession {
public:
    struct Limits {
        std::size_t max_queued_messages = 256;
        std::size_t max_queued_bytes = 16 * 1024 * 1024;
        StandardClient::Limits client{};
        StandardServer::Limits server{};
        wire::Limits wire_limits{};
    };

    StandardLocalSession(CapabilityTable&, CapabilityId bootstrap);
    StandardLocalSession(CapabilityTable&, CapabilityId bootstrap, Limits);
    ~StandardLocalSession();
    StandardLocalSession(const StandardLocalSession&) = delete;
    StandardLocalSession& operator=(const StandardLocalSession&) = delete;

    // Bootstrap, submit, consume, cancel and release through the existing client.
    // Send failures are reported by the client and terminate the connection.
    [[nodiscard]] StandardClient& client() noexcept { return client_; }

    // Deliver at most budget wire messages. An empty queue or zero budget is
    // successful. A requested stop leaves undelivered messages queued for a
    // later pump; the token is also passed to the server's capability calls.
    [[nodiscard]] ClientResult<std::size_t> pump(std::size_t budget, std::stop_token stop = {});
    [[nodiscard]] std::size_t queued() const noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }

    // Close both endpoints and discard queued frames. The application retains
    // ownership of the capability table and its original bootstrap reference.
    void close() noexcept;

private:
    enum class Fault { none, encoding, capacity, transport };
    Limits limits_;
    std::deque<::cx::Buffer> to_server_;
    std::deque<::cx::Buffer> to_client_;
    std::size_t queued_bytes_ = 0;
    Fault fault_ = Fault::none;
    bool closed_ = false;
    bool server_turn_ = true;
    StandardClient client_;
    StandardServer server_;

    bool enqueue(std::deque<::cx::Buffer>&, const Message&);
    [[nodiscard]] ClientError fault_error() const;
};

} // namespace cx::model::capnp::rpc::standard
