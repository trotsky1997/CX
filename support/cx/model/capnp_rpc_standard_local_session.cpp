// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_local_session.hpp>

#include <utility>

namespace cx::model::capnp::rpc::standard {

StandardLocalSession::StandardLocalSession(CapabilityTable& table, CapabilityId bootstrap)
    : StandardLocalSession(table, bootstrap, Limits{}) {}

StandardLocalSession::StandardLocalSession(CapabilityTable& table, CapabilityId bootstrap, Limits limits)
    : limits_(limits),
      client_([this](const Message& message) { return enqueue(to_server_, message); }, limits.client),
      server_(table, bootstrap,
          [this](const Message& message) { return enqueue(to_client_, message); }, limits.server) {}

StandardLocalSession::~StandardLocalSession() { close(); }

std::size_t StandardLocalSession::queued() const noexcept {
    return to_server_.size() + to_client_.size();
}

bool StandardLocalSession::enqueue(std::deque<::cx::Buffer>& queue, const Message& message) {
    if (closed_ || fault_ != Fault::none) return false;
    if (queued() >= limits_.max_queued_messages) {
        fault_ = Fault::capacity;
        return false;
    }
    try {
        auto frame = encode_message(message, limits_.wire_limits);
        if (!frame) {
            fault_ = Fault::encoding;
            return false;
        }
        const auto size = frame->bytes().size();
        if (size > limits_.max_queued_bytes - queued_bytes_) {
            fault_ = Fault::capacity;
            return false;
        }
        queue.push_back(std::move(*frame));
        queued_bytes_ += size;
        return true;
    } catch (...) {
        // Send callbacks report failure without unwinding through an endpoint.
        fault_ = Fault::transport;
        return false;
    }
}

ClientError StandardLocalSession::fault_error() const {
    switch (fault_) {
    case Fault::encoding: return {ClientErrorCode::encoding, "Local RPC frame encoding failed"};
    case Fault::capacity: return {ClientErrorCode::transport, "Local RPC wire queue limit reached"};
    case Fault::transport: return {ClientErrorCode::transport, "Local RPC transport failed"};
    case Fault::none: break;
    }
    return {ClientErrorCode::closed, "Local RPC session is closed"};
}

ClientResult<std::size_t> StandardLocalSession::pump(std::size_t budget, std::stop_token stop) {
    if (fault_ != Fault::none) {
        close();
        return std::unexpected(fault_error());
    }
    if (closed_) return std::unexpected(fault_error());
    std::size_t delivered = 0;
    while (delivered < budget && queued() != 0) {
        if (stop.stop_requested())
            return std::unexpected(ClientError{ClientErrorCode::canceled, "Local RPC pump canceled"});

        const bool to_server = !to_server_.empty() && (to_client_.empty() || server_turn_);
        auto& queue = to_server ? to_server_ : to_client_;
        auto frame = std::move(queue.front());
        queue.pop_front();
        queued_bytes_ -= frame.bytes().size();
        server_turn_ = !to_server;

        auto message = decode_message(frame.bytes(), limits_.wire_limits);
        if (!message) {
            fault_ = Fault::transport;
            close();
            return std::unexpected(ClientError{ClientErrorCode::invalid_message, "Local RPC frame decoding failed"});
        }
        if (to_server) {
            auto received = server_.receive(*message, stop);
            if (!received || fault_ != Fault::none) {
                if (fault_ == Fault::none) fault_ = Fault::transport;
                auto error = fault_error();
                if (!received && fault_ == Fault::transport) error.reason = received.error().message;
                close();
                return std::unexpected(std::move(error));
            }
        } else {
            auto received = client_.receive(std::move(*message));
            if (!received || fault_ != Fault::none) {
                if (fault_ != Fault::none) {
                    auto error = fault_error();
                    close();
                    return std::unexpected(std::move(error));
                }
                auto error = received.error();
                fault_ = Fault::transport;
                close();
                return std::unexpected(std::move(error));
            }
        }
        ++delivered;
    }
    return delivered;
}

void StandardLocalSession::close() noexcept {
    if (closed_) return;
    // Suppress sends during endpoint teardown. Both endpoints are local and
    // server close releases its exports even when the wire is unavailable.
    closed_ = true;
    client_.close();
    server_.close();
    to_server_.clear();
    to_client_.clear();
    queued_bytes_ = 0;
}

} // namespace cx::model::capnp::rpc::standard
